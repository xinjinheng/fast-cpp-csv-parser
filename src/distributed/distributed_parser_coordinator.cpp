#include "csv/distributed/distributed_parser_coordinator.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <algorithm>
#include <chrono>
#include <random>

namespace csv {
namespace distributed {

DistributedParserCoordinator::DistributedParserCoordinator()
    : running_(false)
{
}

DistributedParserCoordinator::~DistributedParserCoordinator()
{
    stop();
}

void DistributedParserCoordinator::start(const std::string& address, int port)
{
    if (running_) {
        return;
    }

    running_ = true;

    // Initialize communication
    init_communication(address, port);

    // Start heartbeat and fault detection threads
    heartbeat_thread_ = std::thread([this]() { monitor_heartbeats(); });
    fault_detection_thread_ = std::thread([this]() { detect_faults(); });
}

void DistributedParserCoordinator::stop()
{
    if (!running_) {
        return;
    }

    running_ = false;

    // Stop all jobs
    std::lock_guard<std::mutex> jobs_lock(jobs_mutex_);
    for (auto& pair : jobs_) {
        Job& job = pair.second;
        job.running = false;
        if (job.job_thread.joinable()) {
            job.job_thread.join();
        }
    }

    // Stop communicator
    if (communicator_) {
        communicator_->stop();
    }

    // Join threads
    if (heartbeat_thread_.joinable()) {
        heartbeat_thread_.join();
    }
    if (fault_detection_thread_.joinable()) {
        fault_detection_thread_.join();
    }
}

std::string DistributedParserCoordinator::create_job(const JobConfig& config)
{
    std::string job_id = generate_job_id();
    
    Job job;
    job.id = job_id;
    job.config = config;
    job.progress.state = JobState::CREATED;
    job.progress.total_chunks = 0;
    job.progress.completed_chunks = 0;
    job.progress.failed_chunks = 0;
    job.progress.total_rows = 0;
    job.progress.processed_rows = 0;
    job.progress.elapsed_time = 0.0;
    job.running = false;

    std::lock_guard<std::mutex> lock(jobs_mutex_);
    jobs_[job_id] = std::move(job);

    return job_id;
}

bool DistributedParserCoordinator::start_job(const std::string& job_id)
{
    std::lock_guard<std::mutex> lock(jobs_mutex_);
    auto it = jobs_.find(job_id);

    if (it == jobs_.end()) {
        return false;
    }

    Job& job = it->second;

    if (job.progress.state != JobState::CREATED) {
        return false;
    }

    // Start the job in a separate thread
    job.running = true;
    job.job_thread = std::thread([this, &job]() {
        process_job(job);
    });

    return true;
}

bool DistributedParserCoordinator::cancel_job(const std::string& job_id)
{
    std::lock_guard<std::mutex> lock(jobs_mutex_);
    auto it = jobs_.find(job_id);

    if (it == jobs_.end()) {
        return false;
    }

    Job& job = it->second;

    if (job.progress.state != JobState::RUNNING) {
        return false;
    }

    job.running = false;
    job.progress.state = JobState::CANCELLED;

    // Notify completion callback
    notify_job_completion(job);

    return true;
}

DistributedParserCoordinator::JobProgress DistributedParserCoordinator::get_job_progress(const std::string& job_id) const
{
    std::lock_guard<std::mutex> lock(jobs_mutex_);
    auto it = jobs_.find(job_id);

    if (it == jobs_.end()) {
        throw DistributedParserException("Job not found: " + job_id);
    }

    return it->second.progress;
}

std::vector<std::string> DistributedParserCoordinator::get_all_jobs() const
{
    std::lock_guard<std::mutex> lock(jobs_mutex_);
    std::vector<std::string> job_ids;

    for (const auto& pair : jobs_) {
        job_ids.push_back(pair.first);
    }

    return job_ids;
}

void DistributedParserCoordinator::register_progress_callback(JobProgressCallback callback)
{
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    progress_callback_ = std::move(callback);
}

void DistributedParserCoordinator::register_completion_callback(JobCompletionCallback callback)
{
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    completion_callback_ = std::move(callback);
}

void DistributedParserCoordinator::add_worker(const std::string& address, int port)
{
    // In a real implementation, we would connect to the worker node
    // and exchange node information. For now, we'll create a NodeInfo
    // and add it to the workers list.
    NodeCommunicator::NodeInfo worker;
    worker.id = "worker_" + std::to_string(workers_.size() + 1);
    worker.address = address;
    worker.port = port;
    worker.type = NodeCommunicator::NodeType::WORKER;
    worker.is_alive = true;
    worker.cpu_load = 0.0;
    worker.memory_usage = 0.0;
    worker.io_load = 0.0;
    worker.tasks_completed = 0;

    std::lock_guard<std::mutex> lock(workers_mutex_);
    workers_[worker.id] = worker;
}

void DistributedParserCoordinator::remove_worker(const std::string& node_id)
{
    std::lock_guard<std::mutex> lock(workers_mutex_);
    workers_.erase(node_id);
}

std::vector<NodeCommunicator::NodeInfo> DistributedParserCoordinator::get_cluster_status() const
{
    std::lock_guard<std::mutex> lock(workers_mutex_);
    std::vector<NodeCommunicator::NodeInfo> cluster_status;

    for (const auto& pair : workers_) {
        cluster_status.push_back(pair.second);
    }

    return cluster_status;
}

void DistributedParserCoordinator::init_communication(const std::string& address, int port)
{
    // Create node communicator in master mode
    communicator_ = std::make_unique<NodeCommunicator>(
        NodeCommunicator::NodeType::MASTER, address, port);

    // Register handlers
    communicator_->register_node_status_handler(
        [this](const NodeCommunicator::NodeInfo& status) {
            handle_node_status(status);
        });

    communicator_->register_task_result_handler(
        [this](const NodeCommunicator::TaskResult& result) {
            handle_task_result(result);
        });

    // Start the communicator
    communicator_->start();
}

void DistributedParserCoordinator::handle_node_status(const NodeCommunicator::NodeInfo& status)
{
    std::lock_guard<std::mutex> lock(workers_mutex_);
    
    if (status.type == NodeCommunicator::NodeType::WORKER) {
        workers_[status.id] = status;
    }
}

void DistributedParserCoordinator::handle_task_result(const NodeCommunicator::TaskResult& result)
{
    std::lock_guard<std::mutex> lock(jobs_mutex_);
    
    // Find the job associated with this task
    std::string job_id;
    std::string chunk_file;
    
    // Extract job ID and chunk file from task ID (format: job_id:chunk_index)
    size_t delimiter_pos = result.task_id.find(':');
    if (delimiter_pos != std::string::npos) {
        job_id = result.task_id.substr(0, delimiter_pos);
        chunk_file = result.task_id.substr(delimiter_pos + 1);
    }
    
    auto job_it = jobs_.find(job_id);
    if (job_it == jobs_.end()) {
        return;
    }
    
    Job& job = job_it->second;
    
    if (!job.running || job.progress.state != JobState::RUNNING) {
        return;
    }
    
    if (result.success) {
        // Parse the result data
        std::vector<AggregationResult> chunk_results;
        std::istringstream iss(result.result_data);
        std::string line;
        
        while (std::getline(iss, line)) {
            if (line.empty()) {
                continue;
            }
            
            size_t column_delimiter = line.find(',');
            size_t operation_delimiter = line.find(',', column_delimiter + 1);
            size_t result_delimiter = line.find(',', operation_delimiter + 1);
            size_t count_delimiter = line.find(',', result_delimiter + 1);
            
            if (column_delimiter == std::string::npos ||
                operation_delimiter == std::string::npos ||
                result_delimiter == std::string::npos ||
                count_delimiter == std::string::npos) {
                continue;
            }
            
            AggregationResult agg_result;
            agg_result.column = line.substr(0, column_delimiter);
            agg_result.operation = static_cast<AggregationOperation>(
                std::stoi(line.substr(column_delimiter + 1, operation_delimiter - column_delimiter - 1)));
            agg_result.result = line.substr(operation_delimiter + 1, result_delimiter - operation_delimiter - 1);
            agg_result.count = std::stoull(line.substr(result_delimiter + 1, count_delimiter - result_delimiter - 1));
            
            chunk_results.push_back(std::move(agg_result));
        }
        
        // Store the results
        job.chunk_results[chunk_file] = std::move(chunk_results);
        job.progress.completed_chunks++;
        job.progress.processed_rows += result.rows_processed;
        
        // Remove from failed chunks if it was there
        job.failed_chunks.erase(chunk_file);
        
        // Update job progress
        update_job_progress(job);
        
        // Check if all chunks are completed
        if (job.progress.completed_chunks == job.progress.total_chunks) {
            // Aggregate the results
            aggregate_results(job);
            
            // Mark job as completed
            job.progress.state = JobState::COMPLETED;
            job.running = false;
            
            // Notify completion
            notify_job_completion(job);
        }
    } else {
        // Task failed
        job.progress.failed_chunks++;
        job.failed_chunks.insert(chunk_file);
        job.chunk_retries[chunk_file]++;
        
        // Update job progress
        update_job_progress(job);
        
        // Check if we should retry
        if (job.chunk_retries[chunk_file] <= job.config.max_retries) {
            // Retry the failed chunk
            retry_failed_chunks(job);
        } else {
            // Max retries exceeded
            job.progress.state = JobState::FAILED;
            job.running = false;
            
            // Notify completion
            notify_job_completion(job);
        }
    }
}

void DistributedParserCoordinator::split_file(Job& job)
{
    try {
        FileSplitter splitter(job.config.input_file, {
            job.config.chunk_size,
            job.config.max_chunks,
            job.config.keep_header,
            job.config.output_dir,
            job.config.file_prefix
        });
        
        job.split_result = splitter.split();
        job.progress.total_chunks = job.split_result.total_chunks;
        job.progress.total_rows = job.split_result.total_lines - 
                                  (job.config.keep_header ? 1 : 0);
    } catch (const std::exception& e) {
        job.progress.state = JobState::FAILED;
        throw DistributedParserException("File splitting failed: " + std::string(e.what()));
    }
}

void DistributedParserCoordinator::assign_tasks(Job& job)
{
    std::lock_guard<std::mutex> workers_lock(workers_mutex_);
    
    if (workers_.empty()) {
        throw DistributedParserException("No worker nodes available");
    }
    
    // Round-robin task assignment
    auto worker_it = workers_.begin();
    
    for (const std::string& chunk_file : job.split_result.chunk_files) {
        // Find the next available worker
        std::string worker_id = get_next_available_worker();
        
        if (worker_id.empty()) {
            throw DistributedParserException("No available workers for task assignment");
        }
        
        // Create task
        NodeCommunicator::Task task;
        task.id = job.id + ":" + chunk_file;
        task.chunk_file = chunk_file;
        task.operation = "aggregate";
        
        // Add aggregation parameters
        for (const auto& pair : job.config.aggregation_operations) {
            task.parameters["aggregation_" + pair.first] = 
                std::to_string(static_cast<int>(pair.second));
        }
        
        // Send task to worker
        if (communicator_->send_task(worker_id, task)) {
            job.chunk_assignment[chunk_file] = worker_id;
        } else {
            job.failed_chunks.insert(chunk_file);
            job.chunk_retries[chunk_file] = 1;
        }
        
        // Move to next worker
        ++worker_it;
        if (worker_it == workers_.end()) {
            worker_it = workers_.begin();
        }
    }
}

void DistributedParserCoordinator::aggregate_results(Job& job)
{
    std::map<std::string, std::map<AggregationOperation, std::vector<std::string>>> results;
    std::map<std::string, std::map<AggregationOperation, size_t>> counts;
    
    // Collect all results
    for (const auto& pair : job.chunk_results) {
        const std::vector<AggregationResult>& chunk_results = pair.second;
        
        for (const AggregationResult& result : chunk_results) {
            results[result.column][result.operation].push_back(result.result);
            counts[result.column][result.operation] += result.count;
        }
    }
    
    // Aggregate results for each column and operation
    for (const auto& column_pair : results) {
        const std::string& column = column_pair.first;
        const auto& operations = column_pair.second;
        
        for (const auto& operation_pair : operations) {
            AggregationOperation operation = operation_pair.first;
            const std::vector<std::string>& values = operation_pair.second;
            size_t total_count = counts[column][operation];
            
            std::string aggregated_result;
            
            switch (operation) {
                case AggregationOperation::SUM:
                case AggregationOperation::AVG: {
                    // Sum all values
                    double sum = 0.0;
                    for (const std::string& value : values) {
                        sum += std::stod(value);
                    }
                    
                    if (operation == AggregationOperation::AVG) {
                        if (total_count > 0) {
                            sum /= total_count;
                        }
                    }
                    
                    aggregated_result = std::to_string(sum);
                    break;
                }
                case AggregationOperation::COUNT:
                    aggregated_result = std::to_string(total_count);
                    break;
                case AggregationOperation::MIN:
                    if (!values.empty()) {
                        aggregated_result = *std::min_element(values.begin(), values.end());
                    }
                    break;
                case AggregationOperation::MAX:
                    if (!values.empty()) {
                        aggregated_result = *std::max_element(values.begin(), values.end());
                    }
                    break;
                case AggregationOperation::CUSTOM:
                    if (job.config.custom_aggregator) {
                        // For custom aggregation, we need to pass all values
                        // This is a simplified implementation
                        aggregated_result = job.config.custom_aggregator({
                            {"column", column},
                            {"operation", "custom"},
                            {"values", values[0]} // Pass first value as example
                        });
                    }
                    break;
            }
            
            job.progress.aggregate_results[column + "_" + 
                std::to_string(static_cast<int>(operation))] = aggregated_result;
        }
    }
}

void DistributedParserCoordinator::process_job(Job& job)
{
    auto start_time = std::chrono::high_resolution_clock::now();
    
    try {
        job.progress.state = JobState::RUNNING;
        update_job_progress(job);
        
        // Split the input file
        split_file(job);
        
        // Assign tasks to workers
        assign_tasks(job);
        
        // Wait for all tasks to complete or job to be cancelled
        while (job.running && 
               job.progress.completed_chunks + job.progress.failed_chunks < job.progress.total_chunks) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        
        if (!job.running && job.progress.state != JobState::CANCELLED) {
            job.progress.state = JobState::FAILED;
        }
        
    } catch (const std::exception& e) {
        job.progress.state = JobState::FAILED;
        std::cerr << "Job failed: " << e.what() << std::endl;
    }
    
    auto end_time = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double> elapsed = end_time - start_time;
    job.progress.elapsed_time = elapsed.count();
    
    if (job.progress.state != JobState::RUNNING) {
        notify_job_completion(job);
    }
}

void DistributedParserCoordinator::monitor_heartbeats()
{
    while (running_) {
        std::this_thread::sleep_for(std::chrono::seconds(5));
        
        // Send heartbeat to all workers
        std::lock_guard<std::mutex> lock(workers_mutex_);
        
        for (auto& pair : workers_) {
            NodeCommunicator::NodeInfo& worker = pair.second;
            if (worker.is_alive) {
                // In a real implementation, we would send a heartbeat message
                // For now, we'll just simulate it
                worker.cpu_load = (worker.cpu_load + 0.1) * 0.9; // Simulate changing CPU load
            }
        }
    }
}

void DistributedParserCoordinator::detect_faults()
{
    while (running_) {
        std::this_thread::sleep_for(std::chrono::seconds(10));
        
        std::lock_guard<std::mutex> workers_lock(workers_mutex_);
        std::vector<std::string> dead_workers;
        
        // Detect dead workers
        for (const auto& pair : workers_) {
            const NodeCommunicator::NodeInfo& worker = pair.second;
            if (!worker.is_alive) {
                dead_workers.push_back(worker.id);
            }
        }
        
        // Handle dead workers
        for (const std::string& worker_id : dead_workers) {
            std::lock_guard<std::mutex> jobs_lock(jobs_mutex_);
            
            // Find all jobs that have tasks assigned to this worker
            for (auto& job_pair : jobs_) {
                Job& job = job_pair.second;
                
                if (!job.running || job.progress.state != JobState::RUNNING) {
                    continue;
                }
                
                // Find all chunks assigned to the dead worker
                std::vector<std::string> chunks_to_reassign;
                
                for (const auto& assignment : job.chunk_assignment) {
                    if (assignment.second == worker_id) {
                        chunks_to_reassign.push_back(assignment.first);
                    }
                }
                
                // Reassign the chunks
                for (const std::string& chunk_file : chunks_to_reassign) {
                    job.failed_chunks.insert(chunk_file);
                    job.chunk_retries[chunk_file]++;
                }
                
                // Retry failed chunks
                retry_failed_chunks(job);
            }
            
            // Remove the dead worker from the list
            workers_.erase(worker_id);
        }
    }
}

void DistributedParserCoordinator::retry_failed_chunks(Job& job)
{
    std::lock_guard<std::mutex> workers_lock(workers_mutex_);
    
    if (workers_.empty()) {
        return;
    }
    
    // Find failed chunks that can be retried
    std::vector<std::string> chunks_to_retry;
    
    for (const std::string& chunk_file : job.failed_chunks) {
        if (job.chunk_retries[chunk_file] <= job.config.max_retries) {
            chunks_to_retry.push_back(chunk_file);
        }
    }
    
    // Reassign the failed chunks
    for (const std::string& chunk_file : chunks_to_retry) {
        // Find the next available worker
        std::string worker_id = get_next_available_worker();
        
        if (worker_id.empty()) {
            continue;
        }
        
        // Create task
        NodeCommunicator::Task task;
        task.id = job.id + ":" + chunk_file;
        task.chunk_file = chunk_file;
        task.operation = "aggregate";
        
        // Add aggregation parameters
        for (const auto& pair : job.config.aggregation_operations) {
            task.parameters["aggregation_" + pair.first] = 
                std::to_string(static_cast<int>(pair.second));
        }
        
        // Send task to worker
        if (communicator_->send_task(worker_id, task)) {
            job.chunk_assignment[chunk_file] = worker_id;
            job.progress.failed_chunks--;
        } else {
            job.chunk_retries[chunk_file]++;
        }
    }
}

std::string DistributedParserCoordinator::get_next_available_worker()
{
    std::lock_guard<std::mutex> lock(workers_mutex_);
    
    if (workers_.empty()) {
        return "";
    }
    
    // Find the worker with the lowest CPU load
    std::string best_worker;
    double min_load = std::numeric_limits<double>::max();
    
    for (const auto& pair : workers_) {
        const NodeCommunicator::NodeInfo& worker = pair.second;
        
        if (worker.is_alive && worker.cpu_load < min_load) {
            min_load = worker.cpu_load;
            best_worker = worker.id;
        }
    }
    
    return best_worker;
}

void DistributedParserCoordinator::update_job_progress(const Job& job)
{
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    
    if (progress_callback_) {
        progress_callback_(job.id, job.progress);
    }
}

void DistributedParserCoordinator::notify_job_completion(const Job& job)
{
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    
    if (completion_callback_) {
        completion_callback_(job.id, job.progress);
    }
}

std::string DistributedParserCoordinator::generate_job_id() const
{
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<> dis(0, 15);
    
    auto now = std::chrono::system_clock::now();
    auto now_ms = std::chrono::time_point_cast<std::chrono::milliseconds>(now);
    auto value = now_ms.time_since_epoch().count();
    
    std::stringstream ss;
    ss << "job_" << value;
    
    // Add random hex characters to ensure uniqueness
    for (int i = 0; i < 8; ++i) {
        int val = dis(gen);
        ss << (val < 10 ? '0' + val : 'a' + val - 10);
    }
    
    return ss.str();
}

} // namespace distributed
} // namespace csv