#ifndef DISTRIBUTED_PARSER_COORDINATOR_H
#define DISTRIBUTED_PARSER_COORDINATOR_H

#include "csv/distributed/file_splitter.h"
#include "csv/distributed/node_communicator.h"
#include <vector>
#include <map>
#include <set>
#include <atomic>
#include <thread>
#include <condition_variable>
#include <functional>
#include <memory>

namespace csv {
namespace distributed {

class DistributedParserCoordinator {
public:
    enum class JobState {
        CREATED,
        RUNNING,
        COMPLETED,
        FAILED,
        CANCELLED
    };

    enum class AggregationOperation {
        SUM,
        AVG,
        COUNT,
        MIN,
        MAX,
        CUSTOM
    };

    struct JobConfig {
        std::string input_file;
        size_t chunk_size = 1024 * 1024 * 100; // 100MB default
        size_t max_chunks = 0; // 0 means unlimited
        bool keep_header = true;
        std::string output_dir;
        std::string file_prefix = "chunk";
        
        // Aggregation settings
        std::vector<std::string> aggregate_columns;
        std::map<std::string, AggregationOperation> aggregation_operations;
        std::function<std::string(const std::map<std::string, std::string>&)> custom_aggregator;
        
        // Fault tolerance settings
        int max_retries = 3;
        int heartbeat_interval = 5; // seconds
        int timeout = 60; // seconds
    };

    struct JobProgress {
        JobState state;
        size_t total_chunks;
        size_t completed_chunks;
        size_t failed_chunks;
        size_t total_rows;
        size_t processed_rows;
        double elapsed_time;
        std::map<std::string, std::string> aggregate_results;
    };

    struct AggregationResult {
        std::string column;
        AggregationOperation operation;
        std::string result;
        size_t count;
    };

    using JobProgressCallback = std::function<void(const std::string& job_id, const JobProgress& progress)>;
    using JobCompletionCallback = std::function<void(const std::string& job_id, const JobProgress& final_progress)>;

    DistributedParserCoordinator();
    ~DistributedParserCoordinator();

    // Start the coordinator
    void start(const std::string& address, int port);

    // Stop the coordinator
    void stop();

    // Create a new parsing job
    std::string create_job(const JobConfig& config);

    // Start a previously created job
    bool start_job(const std::string& job_id);

    // Cancel a running job
    bool cancel_job(const std::string& job_id);

    // Get job progress
    JobProgress get_job_progress(const std::string& job_id) const;

    // Get all jobs
    std::vector<std::string> get_all_jobs() const;

    // Register progress callback
    void register_progress_callback(JobProgressCallback callback);

    // Register completion callback
    void register_completion_callback(JobCompletionCallback callback);

    // Add a worker node to the cluster
    void add_worker(const std::string& address, int port);

    // Remove a worker node from the cluster
    void remove_worker(const std::string& node_id);

    // Get cluster status
    std::vector<NodeCommunicator::NodeInfo> get_cluster_status() const;

private:
    struct Job {
        std::string id;
        JobConfig config;
        JobProgress progress;
        FileSplitter::SplitResult split_result;
        std::map<std::string, std::string> chunk_assignment;
        std::map<std::string, std::vector<AggregationResult>> chunk_results;
        std::map<std::string, int> chunk_retries;
        std::set<std::string> failed_chunks;
        std::thread job_thread;
        std::atomic<bool> running;
    };

    std::unique_ptr<NodeCommunicator> communicator_;
    std::map<std::string, Job> jobs_;
    std::map<std::string, NodeCommunicator::NodeInfo> workers_;
    
    JobProgressCallback progress_callback_;
    JobCompletionCallback completion_callback_;
    
    mutable std::mutex jobs_mutex_;
    mutable std::mutex workers_mutex_;
    mutable std::mutex callbacks_mutex_;
    
    std::atomic<bool> running_;
    std::thread heartbeat_thread_;
    std::thread fault_detection_thread_;

    // Internal methods
    void init_communication(const std::string& address, int port);
    void handle_node_status(const NodeCommunicator::NodeInfo& status);
    void handle_task_result(const NodeCommunicator::TaskResult& result);
    void split_file(Job& job);
    void assign_tasks(Job& job);
    void aggregate_results(Job& job);
    void process_job(Job& job);
    void monitor_heartbeats();
    void detect_faults();
    void retry_failed_chunks(Job& job);
    std::string get_next_available_worker();
    void update_job_progress(const Job& job);
    void notify_job_completion(const Job& job);
    std::string generate_job_id() const;
};

class DistributedParserException : public std::runtime_error {
public:
    explicit DistributedParserException(const std::string& message)
        : std::runtime_error(message) {}
};

} // namespace distributed
} // namespace csv

#endif // DISTRIBUTED_PARSER_COORDINATOR_H