#ifndef NODE_COMMUNICATOR_H
#define NODE_COMMUNICATOR_H

#include <string>
#include <vector>
#include <memory>
#include <map>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <boost/asio.hpp>
#include <boost/asio/ip/tcp.hpp>

namespace csv {
namespace distributed {

using namespace boost::asio;
using namespace boost::asio::ip;

class NodeCommunicator {
public:
    enum class NodeType {
        MASTER,
        WORKER
    };

    struct NodeInfo {
        std::string id;
        std::string address;
        int port;
        NodeType type;
        bool is_alive;
        double cpu_load;
        double memory_usage;
        double io_load;
        size_t tasks_completed;
    };

    struct Task {
        std::string id;
        std::string chunk_file;
        std::string operation;
        std::map<std::string, std::string> parameters;
    };

    struct TaskResult {
        std::string task_id;
        bool success;
        std::string result_data;
        std::string error_message;
        size_t rows_processed;
        double processing_time;
    };

    using TaskCallback = std::function<void(const TaskResult&)>;
    using NodeStatusCallback = std::function<void(const NodeInfo&)>;

    NodeCommunicator() = delete;
    NodeCommunicator(const NodeCommunicator&) = delete;
    NodeCommunicator& operator=(const NodeCommunicator&) = delete;

    // Constructor for master node
    explicit NodeCommunicator(NodeType type, const std::string& address, int port);

    ~NodeCommunicator();

    // Start the communicator
    void start();

    // Stop the communicator
    void stop();

    // Register a task handler (for worker nodes)
    void register_task_handler(std::function<TaskResult(const Task&)> handler);

    // Register a node status handler (for master node)
    void register_node_status_handler(NodeStatusCallback handler);

    // Register a task result handler (for master node)
    void register_task_result_handler(TaskCallback handler);

    // Send a task to a specific node (master to worker)
    bool send_task(const std::string& node_id, const Task& task);

    // Broadcast a task to all worker nodes (master to workers)
    void broadcast_task(const Task& task);

    // Send a task result to the master (worker to master)
    bool send_task_result(const TaskResult& result);

    // Send node status to the master (worker to master)
    bool send_node_status(const NodeInfo& status);

    // Get list of all nodes (master only)
    std::vector<NodeInfo> get_nodes() const;

    // Get information about a specific node (master only)
    NodeInfo get_node(const std::string& node_id) const;

    // Add a new node to the cluster (master only)
    void add_node(const NodeInfo& node);

    // Remove a node from the cluster (master only)
    void remove_node(const std::string& node_id);

    // Get local node information
    NodeInfo get_local_node_info() const;

    // Update local node status
    void update_local_status(double cpu_load, double memory_usage, double io_load);

private:
    NodeType type_;
    NodeInfo local_node_;
    std::map<std::string, NodeInfo> nodes_;
    std::map<std::string, std::shared_ptr<tcp::socket>> node_sockets_;
    
    std::function<TaskResult(const Task&)> task_handler_;
    NodeStatusCallback node_status_handler_;
    TaskCallback task_result_handler_;

    boost::asio::io_context io_context_;
    std::shared_ptr<tcp::acceptor> acceptor_;
    std::thread io_thread_;
    
    mutable std::mutex nodes_mutex_;
    mutable std::mutex handlers_mutex_;
    mutable std::mutex socket_mutex_;
    
    bool running_;

    // Initialize master node
    void init_master();

    // Initialize worker node
    void init_worker();

    // Accept incoming connections (master only)
    void accept_connections();

    // Handle a new connection
    void handle_connection(std::shared_ptr<tcp::socket> socket);

    // Read data from a socket
    std::string read_data(std::shared_ptr<tcp::socket> socket);

    // Write data to a socket
    bool write_data(std::shared_ptr<tcp::socket> socket, const std::string& data);

    // Process incoming message
    void process_message(const std::string& message, std::shared_ptr<tcp::socket> socket);

    // Process task message (worker only)
    void process_task_message(const std::string& message);

    // Process task result message (master only)
    void process_task_result_message(const std::string& message);

    // Process node status message (master only)
    void process_node_status_message(const std::string& message);

    // Serialize message to JSON
    std::string serialize_message(const std::string& type, const std::string& data);

    // Deserialize message from JSON
    std::pair<std::string, std::string> deserialize_message(const std::string& message);

    // Generate a unique ID
    std::string generate_unique_id() const;
};

class NodeCommunicatorException : public std::runtime_error {
public:
    explicit NodeCommunicatorException(const std::string& message)
        : std::runtime_error(message) {}
};

} // namespace distributed
} // namespace csv

#endif // NODE_COMMUNICATOR_H