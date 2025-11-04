#ifndef LEARNING_ENGINE_H
#define LEARNING_ENGINE_H

#include <vector>
#include <map>
#include <string>
#include <memory>
#include <mutex>
#include <atomic>
#include <unordered_map>
#include <utility>

namespace csv {
namespace ml {

// Forward declarations
class FeatureExtractor;
class PredictionModel;
class OptimizationAdvisor;

class LearningEngine {
public:
    struct ParseTaskInfo {
        std::string file_path;
        size_t file_size;
        size_t line_count;
        size_t average_line_length;
        size_t max_line_length;
        size_t field_count;
        double string_field_ratio;
        double numeric_field_ratio;
        double date_field_ratio;
        double binary_field_ratio;
        double special_char_ratio;
        double empty_field_ratio;
        size_t multi_line_field_count;
        size_t nested_field_count;
        
        // Performance metrics
        double parse_time_seconds;
        double throughput_mb_per_sec;
        double cpu_usage_percent;
        double memory_usage_mb;
        size_t peak_memory_mb;
        size_t thread_count;
        size_t buffer_size;
        bool async_io_enabled;
        bool compression_enabled;
        
        // Outcome
        bool success;
        std::string error_message;
    };

    struct OptimizationParams {
        size_t recommended_thread_count;
        size_t recommended_buffer_size;
        bool recommended_async_io;
        bool recommended_compression;
        double confidence_score;
        std::string optimization_reason;
    };

    struct AnalysisReport {
        std::string report_id;
        std::string file_path;
        std::string timestamp;
        ParseTaskInfo task_info;
        OptimizationParams optimization_params;
        std::map<std::string, double> feature_importance;
        std::vector<std::string> bottleneck_diagnostics;
        std::vector<std::string> code_optimization_suggestions;
        double predicted_throughput_improvement;
    };

    struct ModelStats {
        size_t trained_models_count;
        size_t training_data_count;
        double average_prediction_accuracy;
        double average_confidence_score;
        size_t active_models_count;
    };

    LearningEngine();
    ~LearningEngine();

    LearningEngine(const LearningEngine&) = delete;
    LearningEngine& operator=(const LearningEngine&) = delete;

    // Initialize the learning engine
    void initialize();

    // Shutdown the learning engine
    void shutdown();

    // Record a parse task for learning
    void record_parse_task(const ParseTaskInfo& task_info);

    // Get optimization parameters for a new parse task
    OptimizationParams get_optimization_params(const std::string& file_path);

    // Get optimization parameters based on file features
    OptimizationParams get_optimization_params(const ParseTaskInfo& task_info);

    // Generate an analysis report for a file
    AnalysisReport generate_analysis_report(const std::string& file_path);

    // Generate an analysis report based on task info
    AnalysisReport generate_analysis_report(const ParseTaskInfo& task_info);

    // Update the learning model with new data
    void update_model();

    // Get current model statistics
    ModelStats get_model_stats() const;

    // Enable/disable adaptive optimization
    void set_adaptive_optimization_enabled(bool enabled);

    // Check if adaptive optimization is enabled
    bool is_adaptive_optimization_enabled() const;

    // Register a callback for dynamic parameter updates
    using ParameterUpdateCallback = std::function<void(const OptimizationParams&)>;
    void register_parameter_update_callback(ParameterUpdateCallback callback);

    // Get the feature extractor
    std::shared_ptr<FeatureExtractor> get_feature_extractor() const;

    // Get the prediction model
    std::shared_ptr<PredictionModel> get_prediction_model() const;

    // Get the optimization advisor
    std::shared_ptr<OptimizationAdvisor> get_optimization_advisor() const;

private:
    void load_trained_models();
    void save_trained_models();
    void background_training_loop();
    void analyze_task_data();
    void update_adaptive_parameters();

    std::shared_ptr<FeatureExtractor> feature_extractor_;
    std::shared_ptr<PredictionModel> prediction_model_;
    std::shared_ptr<OptimizationAdvisor> optimization_advisor_;

    std::vector<ParseTaskInfo> task_history_;
    mutable std::mutex task_history_mutex_;

    std::atomic<bool> initialized_;
    std::atomic<bool> running_;
    std::atomic<bool> adaptive_optimization_enabled_;

    std::thread background_training_thread_;
    mutable std::mutex models_mutex_;

    std::vector<ParameterUpdateCallback> parameter_update_callbacks_;
    mutable std::mutex callbacks_mutex_;

    // Cache for optimization parameters
    std::unordered_map<std::string, OptimizationParams> optimization_cache_;
    mutable std::mutex cache_mutex_;

    // Model statistics
    ModelStats model_stats_;
    mutable std::mutex stats_mutex_;
};

class FeatureExtractor {
public:
    struct FileFeatures {
        size_t file_size;
        size_t line_count;
        size_t average_line_length;
        size_t max_line_length;
        size_t field_count;
        double string_field_ratio;
        double numeric_field_ratio;
        double date_field_ratio;
        double binary_field_ratio;
        double special_char_ratio;
        double empty_field_ratio;
        size_t multi_line_field_count;
        size_t nested_field_count;
        double field_type_entropy;
        double line_length_variance;
    };

    FeatureExtractor() = default;
    ~FeatureExtractor() = default;

    // Extract features from a CSV file
    FileFeatures extract_features(const std::string& file_path);

    // Extract features from parse task info
    FileFeatures extract_features(const LearningEngine::ParseTaskInfo& task_info);

    // Convert features to a vector for model input
    std::vector<double> features_to_vector(const FileFeatures& features) const;

    // Convert vector to features
    FileFeatures vector_to_features(const std::vector<double>& feature_vector) const;

    // Get feature names
    std::vector<std::string> get_feature_names() const;

    // Normalize feature vector
    std::vector<double> normalize_features(const std::vector<double>& feature_vector) const;

    // Denormalize feature vector
    std::vector<double> denormalize_features(const std::vector<double>& normalized_vector) const;

private:
    void calculate_statistics(const std::string& file_path, FileFeatures& features);
    void calculate_field_statistics(const std::string& file_path, FileFeatures& features);
    double calculate_entropy(const std::map<std::string, size_t>& distribution) const;
    double calculate_variance(const std::vector<size_t>& values) const;

    // Feature normalization parameters
    std::vector<double> feature_means_;
    std::vector<double> feature_stds_;
    bool normalization_params_calculated_;
    mutable std::mutex normalization_mutex_;
};

class PredictionModel {
public:
    struct ModelInput {
        FeatureExtractor::FileFeatures features;
        size_t thread_count;
        size_t buffer_size;
        bool async_io_enabled;
        bool compression_enabled;
    };

    struct ModelOutput {
        double predicted_throughput_mb_per_sec;
        double predicted_cpu_usage;
        double predicted_memory_usage_mb;
        double confidence_score;
    };

    struct Hyperparameters {
        size_t n_estimators = 100;
        double learning_rate = 0.1;
        double max_depth = 5;
        double subsample = 0.8;
        double colsample_bytree = 0.8;
        int random_state = 42;
    };

    PredictionModel() = default;
    ~PredictionModel() = default;

    // Train the model with data
    void train(const std::vector<ModelInput>& inputs, const std::vector<ModelOutput>& outputs);

    // Train the model with parse task history
    void train(const std::vector<LearningEngine::ParseTaskInfo>& task_history);

    // Predict performance for given input
    ModelOutput predict(const ModelInput& input) const;

    // Predict performance for multiple inputs
    std::vector<ModelOutput> predict(const std::vector<ModelInput>& inputs) const;

    // Save the model to file
    void save(const std::string& file_path) const;

    // Load the model from file
    void load(const std::string& file_path);

    // Check if the model is trained
    bool is_trained() const;

    // Set hyperparameters
    void set_hyperparameters(const Hyperparameters& params);

    // Get hyperparameters
    Hyperparameters get_hyperparameters() const;

    // Get feature importance
    std::map<std::string, double> get_feature_importance() const;

private:
    // Internal model implementation (using TensorFlow Lite)
    class ModelImpl;
    std::unique_ptr<ModelImpl> impl_;
    Hyperparameters hyperparams_;
    mutable std::mutex model_mutex_;
};

class OptimizationAdvisor {
public:
    struct OptimizationConstraints {
        size_t max_threads = std::thread::hardware_concurrency();
        size_t min_buffer_size = 4096;
        size_t max_buffer_size = 1048576;
        bool allow_async_io = true;
        bool allow_compression = true;
        double max_cpu_usage = 80.0;
        double max_memory_usage = 8000.0; // MB
    };

    OptimizationAdvisor() = default;
    ~OptimizationAdvisor() = default;

    // Set optimization constraints
    void set_constraints(const OptimizationConstraints& constraints);

    // Get current constraints
    OptimizationConstraints get_constraints() const;

    // Find optimal parameters for given features
    LearningEngine::OptimizationParams find_optimal_parameters(
        const FeatureExtractor::FileFeatures& features,
        const std::shared_ptr<PredictionModel>& model) const;

    // Generate bottleneck diagnostics
    std::vector<std::string> diagnose_bottlenecks(
        const LearningEngine::ParseTaskInfo& task_info) const;

    // Generate code optimization suggestions
    std::vector<std::string> generate_code_suggestions(
        const LearningEngine::ParseTaskInfo& task_info) const;

    // Calculate predicted throughput improvement
    double calculate_throughput_improvement(
        const LearningEngine::ParseTaskInfo& current_task,
        const LearningEngine::OptimizationParams& optimal_params,
        const std::shared_ptr<PredictionModel>& model) const;

private:
    // Generate parameter candidates
    std::vector<PredictionModel::ModelInput> generate_parameter_candidates(
        const FeatureExtractor::FileFeatures& features) const;

    // Evaluate parameter candidates
    std::pair<PredictionModel::ModelInput, PredictionModel::ModelOutput>
    evaluate_candidates(
        const std::vector<PredictionModel::ModelInput>& candidates,
        const std::shared_ptr<PredictionModel>& model) const;

    // Check if parameters meet constraints
    bool check_constraints(
        const PredictionModel::ModelInput& input,
        const PredictionModel::ModelOutput& output) const;

    OptimizationConstraints constraints_;
    mutable std::mutex constraints_mutex_;
};

class LearningException : public std::runtime_error {
public:
    explicit LearningException(const std::string& message)
        : std::runtime_error(message) {}
};

} // namespace ml
} // namespace csv

#endif // LEARNING_ENGINE_H