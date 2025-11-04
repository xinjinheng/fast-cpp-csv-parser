#include "csv/distributed/node_communicator.h"
#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>
#include <boost/date_time/posix_time/posix_time.hpp>
#include <random>
#include <sstream>
#include <chrono>

namespace csv {
namespace distributed {

using namespace boost::property_tree;
using namespace boost::asio;
using namespace boost::asio::ip;
using namespace boost::posix_time;

NodeCommunicator::NodeCommunicator(NodeType type, const std::string& address, int port)
    : type_(type), running_(false)
{
    // Initialize local node information
    local_node_.type = type;
    local_node_.address = address;
    local_node_.port = port;
    local_node_.id = generate_unique_id();
    local_node_.is_alive = true;
    local_node_.cpu_load = 0.0;
    local_node_.memory_usage = 0.0;
    local_node_.io_load = 0.0;
    local_node_.tasks_completed = 0;

    // Add local node to the list
    nodes_[local_node_.id] = local_node_;

    // Initialize based on node type
    if (type == NodeType::MASTER) {
        init_master();
    } else {
        init_worker();
    }
}

NodeCommunicator::~NodeCommunicator()
{
    stop();
}

void NodeCommunicator::start()
{
    if (running_) {
        return;
    }

    running_ = true;
    io_thread_ = std::thread([this]() { io_context_.run(); });
}

void NodeCommunicator::stop()
{
    if (!running_) {
        return;
    }

    running_ = false;
    io_context_.stop();
    
    if (io_thread_.joinable()) {
        io_thread_.join();
    }

    // Close all sockets
    std::lock_guard<std::mutex> lock(socket_mutex_);
    for (auto& pair : node_sockets_) {
        if (pair.second->is_open()) {
            pair.second->close();
        }
    }
}

void NodeCommunicator::register_task_handler(std::function<TaskResult(const Task&)> handler)
{
    std::lock_guard<std::mutex> lock(handlers_mutex_);
    task_handler_ = std::move(handler);
}

void NodeCommunicator::register_node_status_handler(NodeStatusCallback handler)
{
    std::lock_guard<std::mutex> lock(handlers_mutex_);
    node_status_handler_ = std::move(handler);
}

void NodeCommunicator::register_task_result_handler(TaskCallback handler)
{
    std::lock_guard<std::mutex> lock(handlers_mutex_);
    task_result_handler_ = std::move(handler);
}

bool NodeCommunicator::send_task(const std::string& node_id, const Task& task)
{
    std::shared_ptr<tcp::socket> socket = get_node_socket(node_id);
    if (!socket) {
        return false;
    }

    ptree task_pt;
    task_pt.put("id", task.id);
    task_pt.put("chunk_file", task.chunk_file);
    task_pt.put("operation", task.operation);
    
    ptree params_pt;
    for (const auto& param : task.parameters) {
        params_pt.put(param.first, param.second);
    }
    task_pt.add_child("parameters", params_pt);

    std::ostringstream oss;
    json_parser::write_json(oss, task_pt);

    std::string message = serialize_message("task", oss.str());
    return write_data(socket, message);
}

void NodeCommunicator::broadcast_task(const Task& task)
{
    std::lock_guard<std::mutex> lock(nodes_mutex_);
    
    for (const auto& pair : nodes_) {
        const NodeInfo& node = pair.second;
        if (node.type == NodeType::WORKER && node.is_alive) {
            send_task(node.id, task);
        }
    }
}

bool NodeCommunicator::send_task_result(const TaskResult& result)
{
    if (type_ != NodeType::WORKER) {
        return false;
    }

    // Find master node
    std::shared_ptr<tcp::socket> master_socket;
    std::lock_guard<std::mutex> lock(nodes_mutex_);
    
    for (const auto& pair : nodes_) {
        const NodeInfo& node = pair.second;
        if (node.type == NodeType::MASTER && node.is_alive) {
            master_socket = get_node_socket(node.id);
            break;
        }
    }

    if (!master_socket) {
        return false;
    }

    ptree result_pt;
    result_pt.put("task_id", result.task_id);
    result_pt.put("success", result.success);
    result_pt.put("result_data", result.result_data);
    result_pt.put("error_message", result.error_message);
    result_pt.put("rows_processed", result.rows_processed);
    result_pt.put("processing_time", result.processing_time);

    std::ostringstream oss;
    json_parser::write_json(oss, result_pt);

    std::string message = serialize_message("task_result", oss.str());
    return write_data(master_socket, message);
}

bool NodeCommunicator::send_node_status(const NodeInfo& status)
{
    if (type_ != NodeType::WORKER) {
        return false;
    }

    // Find master node
    std::shared_ptr<tcp::socket> master_socket;
    std::lock_guard<std::mutex> lock(nodes_mutex_);
    
    for (const auto& pair : nodes_) {
        const NodeInfo& node = pair.second;
        if (node.type == NodeType::MASTER && node.is_alive) {
            master_socket = get_node_socket(node.id);
            break;
        }
    }

    if (!master_socket) {
        return false;
    }

    ptree status_pt;
    status_pt.put("id", status.id);
    status_pt.put("address", status.address);
    status_pt.put("port", status.port);
    status_pt.put("type", static_cast<int>(status.type));
    status_pt.put("is_alive", status.is_alive);
    status_pt.put("cpu_load", status.cpu_load);
    status_pt.put("memory_usage", status.memory_usage);
    status_pt.put("io_load", status.io_load);
    status_pt.put("tasks_completed", status.tasks_completed);

    std::ostringstream oss;
    json_parser::write_json(oss, status_pt);

    std::string message = serialize_message("node_status", oss.str());
    return write_data(master_socket, message);
}

std::vector<NodeCommunicator::NodeInfo> NodeCommunicator::get_nodes() const
{
    std::lock_guard<std::mutex> lock(nodes_mutex_);
    std::vector<NodeInfo> node_list;
    
    for (const auto& pair : nodes_) {
        node_list.push_back(pair.second);
    }
    
    return node_list;
}

NodeCommunicator::NodeInfo NodeCommunicator::get_node(const std::string& node_id) const
{
    std::lock_guard<std::mutex> lock(nodes_mutex_);
    auto it = nodes_.find(node_id);
    
    if (it == nodes_.end()) {
        throw NodeCommunicatorException("Node not found: " + node_id);
    }
    
    return it->second;
}

void NodeCommunicator::add_node(const NodeInfo& node)
{
    std::lock_guard<std::mutex> lock(nodes_mutex_);
    nodes_[node.id] = node;
}

void NodeCommunicator::remove_node(const std::string& node_id)
{
    std::lock_guard<std::mutex> lock(nodes_mutex_);
    nodes_.erase(node_id);
    
    std::lock_guard<std::mutex> socket_lock(socket_mutex_);
    node_sockets_.erase(node_id);
}

NodeCommunicator::NodeInfo NodeCommunicator::get_local_node_info() const
{
    std::lock_guard<std::mutex> lock(nodes_mutex_);
    return local_node_;
}

void NodeCommunicator::update_local_status(double cpu_load, double memory_usage, double io_load)
{
    std::lock_guard<std::mutex> lock(nodes_mutex_);
    local_node_.cpu_load = cpu_load;
    local_node_.memory_usage = memory_usage;
    local_node_.io_load = io_load;
}

void NodeCommunicator::init_master()
{
    // Create acceptor for incoming connections
    tcp::endpoint endpoint(tcp::v4(), local_node_.port);
    acceptor_ = std::make_shared<tcp::acceptor>(io_context_, endpoint);
    
    // Start accepting connections
    accept_connections();
}

void NodeCommunicator::init_worker()
{
    // In worker mode, we need to connect to the master node
    // This would typically be done via a separate method with master address
    // For now, we'll leave it empty and implement connection logic later
}

void NodeCommunicator::accept_connections()
{
    acceptor_->async_accept([this](const boost::system::error_code& error, tcp::socket socket) {
        if (!error && running_) {
            auto socket_ptr = std::make_shared<tcp::socket>(std::move(socket));
            handle_connection(socket_ptr);
        }
        
        if (running_) {
            accept_connections();
        }
    });
}

void NodeCommunicator::handle_connection(std::shared_ptr<tcp::socket> socket)
{
    // Read the first message to identify the node
    auto buffer = std::make_shared<std::vector<char>>(1024);
    
    socket->async_read_some(buffer_sequence(*buffer),
        [this, socket, buffer](const boost::system::error_code& error, std::size_t bytes_transferred) {
            if (!error && running_) {
                std::string message(buffer->data(), bytes_transferred);
                process_message(message, socket);
            } else {
                // Connection closed or error occurred
                socket->close();
            }
        });
}

std::string NodeCommunicator::read_data(std::shared_ptr<tcp::socket> socket)
{
    boost::system::error_code error;
    char header[4];
    
    // Read message header (4 bytes for message length)
    size_t bytes_read = socket->read_some(buffer_sequence(header), error);
    if (error || bytes_read != 4) {
        return "";
    }
    
    // Convert header to message length
    uint32_t message_length = *reinterpret_cast<uint32_t*>(header);
    
    // Read message body
    std::vector<char> buffer(message_length);
    bytes_read = socket->read_some(buffer_sequence(buffer), error);
    if (error || bytes_read != message_length) {
        return "";
    }
    
    return std::string(buffer.data(), message_length);
}

bool NodeCommunicator::write_data(std::shared_ptr<tcp::socket> socket, const std::string& data)
{
    if (!socket->is_open()) {
        return false;
    }
    
    boost::system::error_code error;
    
    // Write message header (4 bytes for message length)
    uint32_t message_length = static_cast<uint32_t>(data.size());
    char header[4] = {0};
    *reinterpret_cast<uint32_t*>(header) = message_length;
    
    size_t bytes_written = socket->write_some(buffer_sequence(header), error);
    if (error || bytes_written != 4) {
        return false;
    }
    
    // Write message body
    bytes_written = socket->write_some(buffer_sequence(data), error);
    if (error || bytes_written != message_length) {
        return false;
    }
    
    return true;
}

void NodeCommunicator::process_message(const std::string& message, std::shared_ptr<tcp::socket> socket)
{
    auto [message_type, message_data] = deserialize_message(message);
    
    if (message_type == "task") {
        process_task_message(message_data);
    } else if (message_type == "task_result") {
        process_task_result_message(message_data);
    } else if (message_type == "node_status") {
        process_node_status_message(message_data);
    } else if (message_type == "node_register") {
        // Handle node registration
        ptree node_pt;
        std::istringstream iss(message_data);
        json_parser::read_json(iss, node_pt);
        
        NodeInfo node;
        node.id = node_pt.get<std::string>("id");
        node.address = node_pt.get<std::string>("address");
        node.port = node_pt.get<int>("port");
        node.type = static_cast<NodeType>(node_pt.get<int>("type"));
        node.is_alive = node_pt.get<bool>("is_alive");
        node.cpu_load = node_pt.get<double>("cpu_load");
        node.memory_usage = node_pt.get<double>("memory_usage");
        node.io_load = node_pt.get<double>("io_load");
        node.tasks_completed = node_pt.get<size_t>("tasks_completed");
        
        add_node(node);
        
        // Store the socket for this node
        std::lock_guard<std::mutex> lock(socket_mutex_);
        node_sockets_[node.id] = socket;
        
        // Continue reading from this socket
        auto buffer = std::make_shared<std::vector<char>>(1024);
        socket->async_read_some(buffer_sequence(*buffer),
            [this, socket, buffer](const boost::system::error_code& error, std::size_t bytes_transferred) {
                if (!error && running_) {
                    std::string msg(buffer->data(), bytes_transferred);
                    process_message(msg, socket);
                } else {
                    // Connection closed or error occurred
                    socket->close();
                    
                    // Remove the node from the list
                    std::lock_guard<std::mutex> lock(nodes_mutex_);
                    for (auto it = nodes_.begin(); it != nodes_.end(); ++it) {
                        if (node_sockets_[it->first] == socket) {
                            nodes_.erase(it);
                            break;
                        }
                    }
                }
            });
    }
}

void NodeCommunicator::process_task_message(const std::string& message)
{
    if (!task_handler_) {
        return;
    }
    
    ptree task_pt;
    std::istringstream iss(message);
    json_parser::read_json(iss, task_pt);
    
    Task task;
    task.id = task_pt.get<std::string>("id");
    task.chunk_file = task_pt.get<std::string>("chunk_file");
    task.operation = task_pt.get<std::string>("operation");
    
    ptree params_pt = task_pt.get_child("parameters");
    for (const auto& param : params_pt) {
        task.parameters[param.first] = param.second.data();
    }
    
    // Execute the task in a separate thread
    std::thread([this, task]() {
        TaskResult result = task_handler_(task);
        send_task_result(result);
    }).detach();
}

void NodeCommunicator::process_task_result_message(const std::string& message)
{
    if (!task_result_handler_) {
        return;
    }
    
    ptree result_pt;
    std::istringstream iss(message);
    json_parser::read_json(iss, result_pt);
    
    TaskResult result;
    result.task_id = result_pt.get<std::string>("task_id");
    result.success = result_pt.get<bool>("success");
    result.result_data = result_pt.get<std::string>("result_data");
    result.error_message = result_pt.get<std::string>("error_message");
    result.rows_processed = result_pt.get<size_t>("rows_processed");
    result.processing_time = result_pt.get<double>("processing_time");
    
    // Call the task result handler
    task_result_handler_(result);
}

void NodeCommunicator::process_node_status_message(const std::string& message)
{
    ptree status_pt;
    std::istringstream iss(message);
    json_parser::read_json(iss, status_pt);
    
    NodeInfo status;
    status.id = status_pt.get<std::string>("id");
    status.address = status_pt.get<std::string>("address");
    status.port = status_pt.get<int>("port");
    status.type = static_cast<NodeType>(status_pt.get<int>("type"));
    status.is_alive = status_pt.get<bool>("is_alive");
    status.cpu_load = status_pt.get<double>("cpu_load");
    status.memory_usage = status_pt.get<double>("memory_usage");
    status.io_load = status_pt.get<double>("io_load");
    status.tasks_completed = status_pt.get<size_t>("tasks_completed");
    
    // Update node status
    std::lock_guard<std::mutex> lock(nodes_mutex_);
    auto it = nodes_.find(status.id);
    if (it != nodes_.end()) {
        it->second = status;
    }
    
    // Call the node status handler if registered
    if (node_status_handler_) {
        node_status_handler_(status);
    }
}

std::string NodeCommunicator::serialize_message(const std::string& type, const std::string& data)
{
    ptree message_pt;
    message_pt.put("type", type);
    message_pt.put("data", data);
    
    std::ostringstream oss;
    json_parser::write_json(oss, message_pt);
    
    return oss.str();
}

std::pair<std::string, std::string> NodeCommunicator::deserialize_message(const std::string& message)
{
    ptree message_pt;
    std::istringstream iss(message);
    json_parser::read_json(iss, message_pt);
    
    std::string type = message_pt.get<std::string>("type");
    std::string data = message_pt.get<std::string>("data");
    
    return std::make_pair(type, data);
}

std::string NodeCommunicator::generate_unique_id() const
{
    // Generate a unique ID using timestamp and random number
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<> dis(0, 15);
    
    ptime now = microsec_clock::local_time();
    std::stringstream ss;
    ss << now.time_of_day().total_microseconds();
    
    // Add random hex characters to ensure uniqueness
    for (int i = 0; i < 8; ++i) {
        int val = dis(gen);
        ss << (val < 10 ? '0' + val : 'a' + val - 10);
    }
    
    return ss.str();
}

std::shared_ptr<tcp::socket> NodeCommunicator::get_node_socket(const std::string& node_id) const
{
    std::lock_guard<std::mutex> lock(socket_mutex_);
    auto it = node_sockets_.find(node_id);
    
    if (it == node_sockets_.end()) {
        return nullptr;
    }
    
    return it->second;
}

} // namespace distributed
} // namespace csv