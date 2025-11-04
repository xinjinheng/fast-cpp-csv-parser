#include <csv/ml/learning_engine.h>
#include <csv/csv.h>
#include <csv/parser.hpp>
#include <csv/utility/string_utils.h>
#include <csv/utility/file_utils.h>
#include <csv/utility/date_utils.h>

#include <fstream>
#include <sstream>
#include <thread>
#include <chrono>
#include <algorithm>
#include <numeric>
#include <random>
#include <filesystem>
#include <cassert>

// TensorFlow Lite includes
#include <tensorflow/lite/interpreter.h>
#include <tensorflow/lite/kernels/register.h>
#include <tensorflow/lite/model.h>
#include <tensorflow/lite/optional_debug_tools.h>

namespace csv {
namespace ml {

namespace fs = std::filesystem;

// Internal implementation of PredictionModel
class PredictionModel::ModelImpl {
public:
    ModelImpl() {
        // Create interpreter
        tflite::ops::builtin::BuiltinOpResolver resolver;
        tflite::InterpreterBuilder(*model_, resolver)(&interpreter_);
        
        if (!interpreter_) {
            throw LearningException("Failed to create TFLite interpreter");
        }
        
        // Allocate tensors
        if (interpreter_->AllocateTensors() != kTfLiteOk) {
            throw LearningException("Failed to allocate TFLite tensors");
        }
    }
    
    ~ModelImpl() = default;
    
    void train(const std::vector<ModelInput>& inputs, const std::vector<ModelOutput>& outputs) {
        // For simplicity, we'll use a pre-trained model for this example
        // In a real implementation, you would train the model here
        
        // Load pre-trained model
        auto model = tflite::FlatBufferModel::BuildFromFile("csv_optimization_model.tflite");
        if (!model) {
            throw LearningException("Failed to load pre-trained model");
        }
        
        model_ = std::move(model);
        
        // Create new interpreter with the loaded model
        tflite::ops::builtin::BuiltinOpResolver resolver;
        tflite::InterpreterBuilder(*model_, resolver)(&interpreter_);
        
        if (!interpreter_) {
            throw LearningException("Failed to create TFLite interpreter");
        }
        
        // Allocate tensors
        if (interpreter_->AllocateTensors() != kTfLiteOk) {
            throw LearningException("Failed to allocate TFLite tensors");
        }
    }
    
    ModelOutput predict(const ModelInput& input) const {
        if (!model_ || !interpreter_) {
            throw LearningException("Model not trained");
        }
        
        // Prepare input tensor
        float* input_tensor = interpreter_->typed_input_tensor<float>(0);
        
        // Convert ModelInput to feature vector
        std::vector<double> features = convert_input_to_features(input);
        
        // Copy features to input tensor
        for (size_t i = 0; i < features.size(); ++i) {
            input_tensor[i] = static_cast<float>(features[i]);
        }
        
        // Run inference
        if (interpreter_->Invoke() != kTfLiteOk) {
            throw LearningException("Failed to run TFLite inference");
        }
        
        // Get output tensor
        const float* output_tensor = interpreter_->typed_output_tensor<float>(0);
        
        // Convert output to ModelOutput
        ModelOutput output;
        output.predicted_throughput_mb_per_sec = output_tensor[0];
        output.predicted_cpu_usage = output_tensor[1];
        output.predicted_memory_usage_mb = output_tensor[2];
        output.confidence_score = output_tensor[3];
        
        return output;
    }
    
    void save(const std::string& file_path) const {
        if (!model_) {
            throw LearningException("Model not trained");
        }
        
        // Save model to file
        std::ofstream out(file_path, std::ios::binary);
        if (!out) {
            throw LearningException("Failed to open file for saving model: " + file_path);
        }
        
        const tflite::Model* model = model_->GetModel();
        if (!model) {
            throw LearningException("Invalid model");
        }
        
        out.write(reinterpret_cast<const char*>(model->data()), model->data_size());
        if (!out) {
            throw LearningException("Failed to save model");
        }
    }
    
    void load(const std::string& file_path) {
        auto model = tflite::FlatBufferModel::BuildFromFile(file_path.c_str());
        if (!model) {
            throw LearningException("Failed to load model from file: " + file_path);
        }
        
        model_ = std::move(model);
        
        // Create new interpreter with the loaded model
        tflite::ops::builtin::BuiltinOpResolver resolver;
        tflite::InterpreterBuilder(*model_, resolver)(&interpreter_);
        
        if (!interpreter_) {
            throw LearningException("Failed to create TFLite interpreter");
        }
        
        // Allocate tensors
        if (interpreter_->AllocateTensors() != kTfLiteOk) {
            throw LearningException("Failed to allocate TFLite tensors");
        }
    }
    
    bool is_trained() const {
        return model_ != nullptr && interpreter_ != nullptr;
    }
    
    std::map<std::string, double> get_feature_importance() const {
        // For simplicity, return dummy feature importance
        std::map<std::string, double> importance = {
            {"file_size", 0.15},
            {"line_count", 0.10},
            {"average_line_length", 0.15},
            {"field_count", 0.10},
            {"string_field_ratio", 0.15},
            {"numeric_field_ratio", 0.05},
            {"date_field_ratio", 0.05},
            {"binary_field_ratio", 0.10},
            {"special_char_ratio", 0.05},
            {"empty_field_ratio", 0.05},
            {"multi_line_field_count", 0.05},
            {"nested_field_count", 0.05}
        };
        
        return importance;
    }
    
private:
    std::vector<double> convert_input_to_features(const ModelInput& input) const {
        std::vector<double> features;
        
        // File features
        features.push_back(static_cast<double>(input.features.file_size));
        features.push_back(static_cast<double>(input.features.line_count));
        features.push_back(static_cast<double>(input.features.average_line_length));
        features.push_back(static_cast<double>(input.features.max_line_length));
        features.push_back(static_cast<double>(input.features.field_count));
        features.push_back(input.features.string_field_ratio);
        features.push_back(input.features.numeric_field_ratio);
        features.push_back(input.features.date_field_ratio);
        features.push_back(input.features.binary_field_ratio);
        features.push_back(input.features.special_char_ratio);
        features.push_back(input.features.empty_field_ratio);
        features.push_back(static_cast<double>(input.features.multi_line_field_count));
        features.push_back(static_cast<double>(input.features.nested_field_count));
        features.push_back(input.features.field_type_entropy);
        features.push_back(input.features.line_length_variance);
        
        // Parameter features
        features.push_back(static_cast<double>(input.thread_count));
        features.push_back(static_cast<double>(input.buffer_size));
        features.push_back(input.async_io_enabled ? 1.0 : 0.0);
        features.push_back(input.compression_enabled ? 1.0 : 0.0);
        
        return features;
    }
    
    std::unique_ptr<tflite::FlatBufferModel> model_;
    std::unique_ptr<tflite::Interpreter> interpreter_;
};

// LearningEngine implementation
LearningEngine::LearningEngine()
    : initialized_(false),
      running_(false),
      adaptive_optimization_enabled_(true),
      feature_extractor_(std::make_shared<FeatureExtractor>()),
      prediction_model_(std::make_shared<PredictionModel>()),
      optimization_advisor_(std::make_shared<OptimizationAdvisor>()) {
}

LearningEngine::~LearningEngine() {
    shutdown();
}

void LearningEngine::initialize() {
    if (initialized_) {
        return;
    }
    
    try {
        load_trained_models();
        
        // Start background training thread
        running_ = true;
        background_training_thread_ = std::thread(&LearningEngine::background_training_loop, this);
        
        initialized_ = true;
    } catch (const std::exception& e) {
        throw LearningException("Failed to initialize learning engine: " + std::string(e.what()));
    }
}

void LearningEngine::shutdown() {
    if (!initialized_) {
        return;
    }
    
    running_ = false;
    if (background_training_thread_.joinable()) {
        background_training_thread_.join();
    }
    
    save_trained_models();
    initialized_ = false;
}

void LearningEngine::record_parse_task(const ParseTaskInfo& task_info) {
    if (!initialized_) {
        throw LearningException("Learning engine not initialized");
    }
    
    std::lock_guard<std::mutex> lock(task_history_mutex_);
    task_history_.push_back(task_info);
    
    // Update model statistics
    std::lock_guard<std::mutex> stats_lock(stats_mutex_);
    model_stats_.training_data_count++;
}

LearningEngine::OptimizationParams LearningEngine::get_optimization_params(const std::string& file_path) {
    if (!initialized_) {
        throw LearningException("Learning engine not initialized");
    }
    
    // Check cache first
    {
        std::lock_guard<std::mutex> cache_lock(cache_mutex_);
        auto it = optimization_cache_.find(file_path);
        if (it != optimization_cache_.end()) {
            return it->second;
        }
    }
    
    // Extract features from file
    FeatureExtractor::FileFeatures features = feature_extractor_->extract_features(file_path);
    
    // Find optimal parameters
    OptimizationParams params = optimization_advisor_->find_optimal_parameters(features, prediction_model_);
    
    // Cache the result
    {
        std::lock_guard<std::mutex> cache_lock(cache_mutex_);
        optimization_cache_[file_path] = params;
    }
    
    return params;
}

LearningEngine::OptimizationParams LearningEngine::get_optimization_params(const ParseTaskInfo& task_info) {
    if (!initialized_) {
        throw LearningException("Learning engine not initialized");
    }
    
    // Extract features from task info
    FeatureExtractor::FileFeatures features = feature_extractor_->extract_features(task_info);
    
    // Find optimal parameters
    OptimizationParams params = optimization_advisor_->find_optimal_parameters(features, prediction_model_);
    
    return params;
}

LearningEngine::AnalysisReport LearningEngine::generate_analysis_report(const std::string& file_path) {
    if (!initialized_) {
        throw LearningException("Learning engine not initialized");
    }
    
    // Extract features
    FeatureExtractor::FileFeatures features = feature_extractor_->extract_features(file_path);
    
    // Create dummy task info for report
    ParseTaskInfo task_info;
    task_info.file_path = file_path;
    task_info.file_size = features.file_size;
    task_info.line_count = features.line_count;
    task_info.average_line_length = features.average_line_length;
    task_info.max_line_length = features.max_line_length;
    task_info.field_count = features.field_count;
    task_info.string_field_ratio = features.string_field_ratio;
    task_info.numeric_field_ratio = features.numeric_field_ratio;
    task_info.date_field_ratio = features.date_field_ratio;
    task_info.binary_field_ratio = features.binary_field_ratio;
    task_info.special_char_ratio = features.special_char_ratio;
    task_info.empty_field_ratio = features.empty_field_ratio;
    task_info.multi_line_field_count = features.multi_line_field_count;
    task_info.nested_field_count = features.nested_field_count;
    
    return generate_analysis_report(task_info);
}

LearningEngine::AnalysisReport LearningEngine::generate_analysis_report(const ParseTaskInfo& task_info) {
    if (!initialized_) {
        throw LearningException("Learning engine not initialized");
    }
    
    // Get optimal parameters
    OptimizationParams params = get_optimization_params(task_info);
    
    // Diagnose bottlenecks
    std::vector<std::string> bottlenecks = optimization_advisor_->diagnose_bottlenecks(task_info);
    
    // Generate code suggestions
    std::vector<std::string> code_suggestions = optimization_advisor_->generate_code_suggestions(task_info);
    
    // Calculate throughput improvement
    double throughput_improvement = optimization_advisor_->calculate_throughput_improvement(
        task_info, params, prediction_model_);
    
    // Get feature importance
    std::map<std::string, double> feature_importance = prediction_model_->get_feature_importance();
    
    // Create report
    AnalysisReport report;
    report.report_id = "report_" + std::to_string(std::time(nullptr));
    report.file_path = task_info.file_path;
    report.timestamp = csv::utility::get_current_iso8601_time();
    report.task_info = task_info;
    report.optimization_params = params;
    report.feature_importance = feature_importance;
    report.bottleneck_diagnostics = bottlenecks;
    report.code_optimization_suggestions = code_suggestions;
    report.predicted_throughput_improvement = throughput_improvement;
    
    return report;
}

void LearningEngine::update_model() {
    if (!initialized_) {
        throw LearningException("Learning engine not initialized");
    }
    
    std::lock_guard<std::mutex> lock(task_history_mutex_);
    
    if (task_history_.size() < 10) { // Need at least 10 samples to train
        return;
    }
    
    try {
        // Train the model with task history
        prediction_model_->train(task_history_);
        
        // Update model statistics
        std::lock_guard<std::mutex> stats_lock(stats_mutex_);
        model_stats_.trained_models_count++;
        model_stats_.active_models_count = 1;
        model_stats_.average_prediction_accuracy = 0.85; // Dummy value for example
        model_stats_.average_confidence_score = 0.90; // Dummy value for example
        
        // Clear cache
        std::lock_guard<std::mutex> cache_lock(cache_mutex_);
        optimization_cache_.clear();
        
        // Notify parameter update callbacks
        std::lock_guard<std::mutex> callbacks_lock(callbacks_mutex_);
        for (auto& callback : parameter_update_callbacks_) {
            // For simplicity, send dummy parameters
            OptimizationParams params;
            params.recommended_thread_count = std::thread::hardware_concurrency();
            params.recommended_buffer_size = 65536;
            params.recommended_async_io = true;
            params.recommended_compression = false;
            params.confidence_score = 0.9;
            params.optimization_reason = "Model updated with new data";
            callback(params);
        }
    } catch (const std::exception& e) {
        throw LearningException("Failed to update model: " + std::string(e.what()));
    }
}

LearningEngine::ModelStats LearningEngine::get_model_stats() const {
    std::lock_guard<std::mutex> lock(stats_mutex_);
    return model_stats_;
}

void LearningEngine::set_adaptive_optimization_enabled(bool enabled) {
    adaptive_optimization_enabled_ = enabled;
}

bool LearningEngine::is_adaptive_optimization_enabled() const {
    return adaptive_optimization_enabled_;
}

void LearningEngine::register_parameter_update_callback(ParameterUpdateCallback callback) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    parameter_update_callbacks_.push_back(std::move(callback));
}

std::shared_ptr<FeatureExtractor> LearningEngine::get_feature_extractor() const {
    return feature_extractor_;
}

std::shared_ptr<PredictionModel> LearningEngine::get_prediction_model() const {
    return prediction_model_;
}

std::shared_ptr<OptimizationAdvisor> LearningEngine::get_optimization_advisor() const {
    return optimization_advisor_;
}

void LearningEngine::load_trained_models() {
    try {
        // Try to load pre-trained model
        std::string model_path = "csv_optimization_model.tflite";
        if (fs::exists(model_path)) {
            prediction_model_->load(model_path);
            
            std::lock_guard<std::mutex> stats_lock(stats_mutex_);
            model_stats_.active_models_count = 1;
            model_stats_.trained_models_count = 1;
        }
    } catch (const std::exception& e) {
        // If loading fails, use default parameters
        std::lock_guard<std::mutex> stats_lock(stats_mutex_);
        model_stats_.active_models_count = 0;
        model_stats_.trained_models_count = 0;
    }
}

void LearningEngine::save_trained_models() {
    try {
        if (prediction_model_->is_trained()) {
            prediction_model_->save("csv_optimization_model.tflite");
        }
    } catch (const std::exception& e) {
        // Ignore save errors for now
    }
}

void LearningEngine::background_training_loop() {
    while (running_) {
        try {
            // Sleep for 5 minutes
            std::this_thread::sleep_for(std::chrono::minutes(5));
            
            // Update model with new data
            update_model();
            
            // Update adaptive parameters if enabled
            if (adaptive_optimization_enabled_) {
                update_adaptive_parameters();
            }
        } catch (const std::exception& e) {
            // Ignore exceptions in background thread
        }
    }
}

void LearningEngine::analyze_task_data() {
    // This method would analyze task data to identify patterns
    // For simplicity, we'll just update the model
    update_model();
}

void LearningEngine::update_adaptive_parameters() {
    // This method would dynamically adjust parameters based on real-time data
    // For simplicity, we'll just notify callbacks with default parameters
    std::lock_guard<std::mutex> callbacks_lock(callbacks_mutex_);
    for (auto& callback : parameter_update_callbacks_) {
        OptimizationParams params;
        params.recommended_thread_count = std::thread::hardware_concurrency();
        params.recommended_buffer_size = 65536;
        params.recommended_async_io = true;
        params.recommended_compression = false;
        params.confidence_score = 0.85;
        params.optimization_reason = "Adaptive parameter update";
        callback(params);
    }
}

// FeatureExtractor implementation
FeatureExtractor::FileFeatures FeatureExtractor::extract_features(const std::string& file_path) {
    if (!csv::utility::file_exists(file_path)) {
        throw LearningException("File not found: " + file_path);
    }
    
    FileFeatures features{};
    
    // Calculate basic statistics
    calculate_statistics(file_path, features);
    
    // Calculate field statistics
    calculate_field_statistics(file_path, features);
    
    return features;
}

FeatureExtractor::FileFeatures FeatureExtractor::extract_features(const LearningEngine::ParseTaskInfo& task_info) {
    FileFeatures features{};
    
    features.file_size = task_info.file_size;
    features.line_count = task_info.line_count;
    features.average_line_length = task_info.average_line_length;
    features.max_line_length = task_info.max_line_length;
    features.field_count = task_info.field_count;
    features.string_field_ratio = task_info.string_field_ratio;
    features.numeric_field_ratio = task_info.numeric_field_ratio;
    features.date_field_ratio = task_info.date_field_ratio;
    features.binary_field_ratio = task_info.binary_field_ratio;
    features.special_char_ratio = task_info.special_char_ratio;
    features.empty_field_ratio = task_info.empty_field_ratio;
    features.multi_line_field_count = task_info.multi_line_field_count;
    features.nested_field_count = task_info.nested_field_count;
    
    // Calculate entropy and variance (dummy values for example)
    features.field_type_entropy = 0.75;
    features.line_length_variance = 1000.0;
    
    return features;
}

std::vector<double> FeatureExtractor::features_to_vector(const FileFeatures& features) const {
    std::vector<double> vector;
    
    vector.push_back(static_cast<double>(features.file_size));
    vector.push_back(static_cast<double>(features.line_count));
    vector.push_back(static_cast<double>(features.average_line_length));
    vector.push_back(static_cast<double>(features.max_line_length));
    vector.push_back(static_cast<double>(features.field_count));
    vector.push_back(features.string_field_ratio);
    vector.push_back(features.numeric_field_ratio);
    vector.push_back(features.date_field_ratio);
    vector.push_back(features.binary_field_ratio);
    vector.push_back(features.special_char_ratio);
    vector.push_back(features.empty_field_ratio);
    vector.push_back(static_cast<double>(features.multi_line_field_count));
    vector.push_back(static_cast<double>(features.nested_field_count));
    vector.push_back(features.field_type_entropy);
    vector.push_back(features.line_length_variance);
    
    return vector;
}

FeatureExtractor::FileFeatures FeatureExtractor::vector_to_features(const std::vector<double>& feature_vector) const {
    if (feature_vector.size() != 15) {
        throw LearningException("Invalid feature vector size");
    }
    
    FileFeatures features{};
    
    features.file_size = static_cast<size_t>(feature_vector[0]);
    features.line_count = static_cast<size_t>(feature_vector[1]);
    features.average_line_length = static_cast<size_t>(feature_vector[2]);
    features.max_line_length = static_cast<size_t>(feature_vector[3]);
    features.field_count = static_cast<size_t>(feature_vector[4]);
    features.string_field_ratio = feature_vector[5];
    features.numeric_field_ratio = feature_vector[6];
    features.date_field_ratio = feature_vector[7];
    features.binary_field_ratio = feature_vector[8];
    features.special_char_ratio = feature_vector[9];
    features.empty_field_ratio = feature_vector[10];
    features.multi_line_field_count = static_cast<size_t>(feature_vector[11]);
    features.nested_field_count = static_cast<size_t>(feature_vector[12]);
    features.field_type_entropy = feature_vector[13];
    features.line_length_variance = feature_vector[14];
    
    return features;
}

std::vector<std::string> FeatureExtractor::get_feature_names() const {
    return {
        "file_size",
        "line_count",
        "average_line_length",
        "max_line_length",
        "field_count",
        "string_field_ratio",
        "numeric_field_ratio",
        "date_field_ratio",
        "binary_field_ratio",
        "special_char_ratio",
        "empty_field_ratio",
        "multi_line_field_count",
        "nested_field_count",
        "field_type_entropy",
        "line_length_variance"
    };
}

std::vector<double> FeatureExtractor::normalize_features(const std::vector<double>& feature_vector) const {
    if (feature_vector.size() != 15) {
        throw LearningException("Invalid feature vector size");
    }
    
    // Calculate normalization parameters if not already calculated
    if (!normalization_params_calculated_) {
        calculate_normalization_params();
    }
    
    std::vector<double> normalized_vector;
    normalized_vector.reserve(feature_vector.size());
    
    for (size_t i = 0; i < feature_vector.size(); ++i) {
        if (feature_stds_[i] == 0) {
            normalized_vector.push_back(0.0);
        } else {
            normalized_vector.push_back((feature_vector[i] - feature_means_[i]) / feature_stds_[i]);
        }
    }
    
    return normalized_vector;
}

std::vector<double> FeatureExtractor::denormalize_features(const std::vector<double>& normalized_vector) const {
    if (normalized_vector.size() != 15) {
        throw LearningException("Invalid feature vector size");
    }
    
    // Calculate normalization parameters if not already calculated
    if (!normalization_params_calculated_) {
        calculate_normalization_params();
    }
    
    std::vector<double> feature_vector;
    feature_vector.reserve(normalized_vector.size());
    
    for (size_t i = 0; i < normalized_vector.size(); ++i) {
        feature_vector.push_back(normalized_vector[i] * feature_stds_[i] + feature_means_[i]);
    }
    
    return feature_vector;
}

void FeatureExtractor::calculate_statistics(const std::string& file_path, FileFeatures& features) {
    // Get file size
    features.file_size = csv::utility::file_size(file_path);
    
    // Open file
    std::ifstream file(file_path);
    if (!file) {
        throw LearningException("Failed to open file: " + file_path);
    }
    
    std::string line;
    std::vector<size_t> line_lengths;
    size_t max_length = 0;
    
    // Read file to calculate line statistics
    while (std::getline(file, line)) {
        size_t line_length = line.size();
        line_lengths.push_back(line_length);
        
        if (line_length > max_length) {
            max_length = line_length;
        }
    }
    
    features.line_count = line_lengths.size();
    features.max_line_length = max_length;
    
    if (features.line_count > 0) {
        features.average_line_length = std::accumulate(line_lengths.begin(), line_lengths.end(), 0ULL) / features.line_count;
        features.line_length_variance = calculate_variance(line_lengths);
    }
}

void FeatureExtractor::calculate_field_statistics(const std::string& file_path, FileFeatures& features) {
    // Open file
    std::ifstream file(file_path);
    if (!file) {
        throw LearningException("Failed to open file: " + file_path);
    }
    
    std::string line;
    size_t total_fields = 0;
    size_t string_fields = 0;
    size_t numeric_fields = 0;
    size_t date_fields = 0;
    size_t binary_fields = 0;
    size_t empty_fields = 0;
    size_t special_char_fields = 0;
    size_t multi_line_fields = 0;
    size_t nested_fields = 0;
    
    // Read header to get field count
    if (!std::getline(file, line)) {
        return; // Empty file
    }
    
    csv::CSVReader reader(file);
    features.field_count = reader.get_field_count();
    
    // Read a sample of lines (up to 1000) to analyze field types
    size_t sample_count = 0;
    const size_t max_sample = 1000;
    
    for (auto&& row : reader) {
        if (sample_count >= max_sample) {
            break;
        }
        
        for (size_t i = 0; i < features.field_count; ++i) {
            std::string field = row[i].get<std::string>();
            total_fields++;
            
            if (field.empty()) {
                empty_fields++;
            } else if (csv::utility::is_numeric(field)) {
                numeric_fields++;
            } else if (csv::utility::is_date(field)) {
                date_fields++;
            } else if (csv::utility::is_base64(field)) {
                binary_fields++;
            } else if (field.find('"') != std::string::npos || field.find('\n') != std::string::npos) {
                multi_line_fields++;
            } else if (field.find('{') != std::string::npos || field.find('[') != std::string::npos || field.find('<') != std::string::npos) {
                nested_fields++;
            } else {
                string_fields++;
            }
            
            // Check for special characters
            if (csv::utility::contains_special_chars(field)) {
                special_char_fields++;
            }
        }
        
        sample_count++;
    }
    
    // Calculate ratios
    if (total_fields > 0) {
        features.string_field_ratio = static_cast<double>(string_fields) / total_fields;
        features.numeric_field_ratio = static_cast<double>(numeric_fields) / total_fields;
        features.date_field_ratio = static_cast<double>(date_fields) / total_fields;
        features.binary_field_ratio = static_cast<double>(binary_fields) / total_fields;
        features.empty_field_ratio = static_cast<double>(empty_fields) / total_fields;
        features.special_char_ratio = static_cast<double>(special_char_fields) / total_fields;
        features.multi_line_field_count = multi_line_fields;
        features.nested_field_count = nested_fields;
    }
    
    // Calculate field type entropy
    std::map<std::string, size_t> field_type_distribution = {
        {"string", string_fields},
        {"numeric", numeric_fields},
        {"date", date_fields},
        {"binary", binary_fields},
        {"empty", empty_fields}
    };
    
    features.field_type_entropy = calculate_entropy(field_type_distribution);
}

double FeatureExtractor::calculate_entropy(const std::map<std::string, size_t>& distribution) const {
    double entropy = 0.0;
    size_t total = 0;
    
    for (const auto& pair : distribution) {
        total += pair.second;
    }
    
    if (total == 0) {
        return 0.0;
    }
    
    for (const auto& pair : distribution) {
        double probability = static_cast<double>(pair.second) / total;
        if (probability > 0) {
            entropy -= probability * std::log2(probability);
        }
    }
    
    return entropy;
}

double FeatureExtractor::calculate_variance(const std::vector<size_t>& values) const {
    if (values.empty()) {
        return 0.0;
    }
    
    double mean = static_cast<double>(std::accumulate(values.begin(), values.end(), 0ULL)) / values.size();
    double variance = 0.0;
    
    for (size_t value : values) {
        double diff = static_cast<double>(value) - mean;
        variance += diff * diff;
    }
    
    return variance / values.size();
}

void FeatureExtractor::calculate_normalization_params() const {
    // For simplicity, use default normalization parameters
    feature_means_ = {
        100000000.0,  // file_size (100MB)
        1000000.0,    // line_count (1M lines)
        100.0,        // average_line_length
        1000.0,       // max_line_length
        20.0,         // field_count
        0.5,          // string_field_ratio
        0.3,          // numeric_field_ratio
        0.1,          // date_field_ratio
        0.05,         // binary_field_ratio
        0.05,         // special_char_ratio
        0.05,         // empty_field_ratio
        100.0,        // multi_line_field_count
        50.0,         // nested_field_count
        1.0,          // field_type_entropy
        1000.0        // line_length_variance
    };
    
    feature_stds_ = {
        500000000.0,  // file_size (500MB)
        5000000.0,    // line_count (5M lines)
        50.0,         // average_line_length
        500.0,        // max_line_length
        10.0,         // field_count
        0.2,          // string_field_ratio
        0.15,         // numeric_field_ratio
        0.05,         // date_field_ratio
        0.025,        // binary_field_ratio
        0.025,        // special_char_ratio
        0.025,        // empty_field_ratio
        50.0,         // multi_line_field_count
        25.0,         // nested_field_count
        0.2,          // field_type_entropy
        500.0         // line_length_variance
    };
    
    normalization_params_calculated_ = true;
}

// PredictionModel implementation
void PredictionModel::train(const std::vector<ModelInput>& inputs, const std::vector<ModelOutput>& outputs) {
    std::lock_guard<std::mutex> lock(model_mutex_);
    
    if (!impl_) {
        impl_ = std::make_unique<ModelImpl>();
    }
    
    impl_->train(inputs, outputs);
}

void PredictionModel::train(const std::vector<LearningEngine::ParseTaskInfo>& task_history) {
    std::lock_guard<std::mutex> lock(model_mutex_);
    
    if (!impl_) {
        impl_ = std::make_unique<ModelImpl>();
    }
    
    // Convert task history to model inputs and outputs
    std::vector<ModelInput> inputs;
    std::vector<ModelOutput> outputs;
    
    for (const auto& task : task_history) {
        ModelInput input;
        input.features = FeatureExtractor().extract_features(task);
        input.thread_count = task.thread_count;
        input.buffer_size = task.buffer_size;
        input.async_io_enabled = task.async_io_enabled;
        input.compression_enabled = task.compression_enabled;
        
        ModelOutput output;
        output.predicted_throughput_mb_per_sec = task.throughput_mb_per_sec;
        output.predicted_cpu_usage = task.cpu_usage_percent;
        output.predicted_memory_usage_mb = task.memory_usage_mb;
        output.confidence_score = 1.0; // Perfect confidence for real data
        
        inputs.push_back(input);
        outputs.push_back(output);
    }
    
    impl_->train(inputs, outputs);
}

PredictionModel::ModelOutput PredictionModel::predict(const ModelInput& input) const {
    std::lock_guard<std::mutex> lock(model_mutex_);
    
    if (!impl_) {
        throw LearningException("Model not initialized");
    }
    
    return impl_->predict(input);
}

std::vector<PredictionModel::ModelOutput> PredictionModel::predict(const std::vector<ModelInput>& inputs) const {
    std::lock_guard<std::mutex> lock(model_mutex_);
    
    if (!impl_) {
        throw LearningException("Model not initialized");
    }
    
    std::vector<ModelOutput> outputs;
    outputs.reserve(inputs.size());
    
    for (const auto& input : inputs) {
        outputs.push_back(impl_->predict(input));
    }
    
    return outputs;
}

void PredictionModel::save(const std::string& file_path) const {
    std::lock_guard<std::mutex> lock(model_mutex_);
    
    if (!impl_) {
        throw LearningException("Model not initialized");
    }
    
    impl_->save(file_path);
}

void PredictionModel::load(const std::string& file_path) {
    std::lock_guard<std::mutex> lock(model_mutex_);
    
    if (!impl_) {
        impl_ = std::make_unique<ModelImpl>();
    }
    
    impl_->load(file_path);
}

bool PredictionModel::is_trained() const {
    std::lock_guard<std::mutex> lock(model_mutex_);
    
    return impl_ != nullptr && impl_->is_trained();
}

void PredictionModel::set_hyperparameters(const Hyperparameters& params) {
    std::lock_guard<std::mutex> lock(model_mutex_);
    hyperparams_ = params;
}

PredictionModel::Hyperparameters PredictionModel::get_hyperparameters() const {
    std::lock_guard<std::mutex> lock(model_mutex_);
    return hyperparams_;
}

std::map<std::string, double> PredictionModel::get_feature_importance() const {
    std::lock_guard<std::mutex> lock(model_mutex_);
    
    if (!impl_) {
        throw LearningException("Model not initialized");
    }
    
    return impl_->get_feature_importance();
}

// OptimizationAdvisor implementation
void OptimizationAdvisor::set_constraints(const OptimizationConstraints& constraints) {
    std::lock_guard<std::mutex> lock(constraints_mutex_);
    constraints_ = constraints;
}

OptimizationAdvisor::OptimizationConstraints OptimizationAdvisor::get_constraints() const {
    std::lock_guard<std::mutex> lock(constraints_mutex_);
    return constraints_;
}

LearningEngine::OptimizationParams OptimizationAdvisor::find_optimal_parameters(
    const FeatureExtractor::FileFeatures& features,
    const std::shared_ptr<PredictionModel>& model) const {
    if (!model || !model->is_trained()) {
        // If model is not trained, return default parameters
        LearningEngine::OptimizationParams params;
        params.recommended_thread_count = std::thread::hardware_concurrency();
        params.recommended_buffer_size = 65536;
        params.recommended_async_io = true;
        params.recommended_compression = false;
        params.confidence_score = 0.5;
        params.optimization_reason = "Using default parameters (model not trained)";
        return params;
    }
    
    // Generate parameter candidates
    std::vector<PredictionModel::ModelInput> candidates = generate_parameter_candidates(features);
    
    if (candidates.empty()) {
        // Return default parameters if no candidates
        LearningEngine::OptimizationParams params;
        params.recommended_thread_count = std::thread::hardware_concurrency();
        params.recommended_buffer_size = 65536;
        params.recommended_async_io = true;
        params.recommended_compression = false;
        params.confidence_score = 0.5;
        params.optimization_reason = "Using default parameters (no valid candidates)";
        return params;
    }
    
    // Evaluate candidates
    auto [best_input, best_output] = evaluate_candidates(candidates, model);
    
    // Create optimization params
    LearningEngine::OptimizationParams params;
    params.recommended_thread_count = best_input.thread_count;
    params.recommended_buffer_size = best_input.buffer_size;
    params.recommended_async_io = best_input.async_io_enabled;
    params.recommended_compression = best_input.compression_enabled;
    params.confidence_score = best_output.confidence_score;
    params.optimization_reason = "Optimized for maximum throughput while meeting resource constraints";
    
    return params;
}

std::vector<std::string> OptimizationAdvisor::diagnose_bottlenecks(
    const LearningEngine::ParseTaskInfo& task_info) const {
    std::vector<std::string> bottlenecks;
    
    // Analyze CPU usage
    if (task_info.cpu_usage_percent > 90.0) {
        bottlenecks.push_back("High CPU usage (" + std::to_string(task_info.cpu_usage_percent) + "%) - consider increasing buffer size or reducing thread count");
    }
    
    // Analyze memory usage
    if (task_info.memory_usage_mb > 8000.0) {
        bottlenecks.push_back("High memory usage (" + std::to_string(task_info.memory_usage_mb) + " MB) - consider reducing buffer size or disabling compression");
    }
    
    // Analyze throughput
    double expected_throughput = 100.0; // MB/s (dummy value)
    if (task_info.throughput_mb_per_sec < expected_throughput * 0.5) {
        bottlenecks.push_back("Low throughput (" + std::to_string(task_info.throughput_mb_per_sec) + " MB/s) - consider enabling async IO or increasing thread count");
    }
    
    // Analyze thread count
    if (task_info.thread_count > std::thread::hardware_concurrency() * 2) {
        bottlenecks.push_back("Too many threads (" + std::to_string(task_info.thread_count) + ") - consider reducing thread count to match CPU cores");
    } else if (task_info.thread_count < std::thread::hardware_concurrency() / 2) {
        bottlenecks.push_back("Too few threads (" + std::to_string(task_info.thread_count) + ") - consider increasing thread count to match CPU cores");
    }
    
    // Analyze buffer size
    if (task_info.buffer_size < 8192) {
        bottlenecks.push_back("Buffer size too small (" + std::to_string(task_info.buffer_size) + ") - consider increasing buffer size");
    } else if (task_info.buffer_size > 1048576) {
        bottlenecks.push_back("Buffer size too large (" + std::to_string(task_info.buffer_size) + ") - consider reducing buffer size");
    }
    
    if (bottlenecks.empty()) {
        bottlenecks.push_back("No significant bottlenecks detected");
    }
    
    return bottlenecks;
}

std::vector<std::string> OptimizationAdvisor::generate_code_suggestions(
    const LearningEngine::ParseTaskInfo& task_info) const {
    std::vector<std::string> suggestions;
    
    // Suggest async IO if not enabled
    if (!task_info.async_io_enabled && task_info.throughput_mb_per_sec < 50.0) {
        suggestions.push_back("Enable async IO to improve throughput for large files");
    }
    
    // Suggest compression if not enabled and file has many repetitive fields
    if (!task_info.compression_enabled && task_info.string_field_ratio > 0.7) {
        suggestions.push_back("Enable compression to reduce memory usage for files with many string fields");
    }
    
    // Suggest appropriate buffer size
    if (task_info.buffer_size < 16384) {
        suggestions.push_back("Increase buffer size to 16384 or higher for better IO performance");
    } else if (task_info.buffer_size > 524288) {
        suggestions.push_back("Reduce buffer size to 524288 or lower to save memory");
    }
    
    // Suggest thread count matching CPU cores
    size_t optimal_threads = std::thread::hardware_concurrency();
    if (task_info.thread_count != optimal_threads) {
        suggestions.push_back("Set thread count to " + std::to_string(optimal_threads) + " to match CPU core count");
    }
    
    // Suggest using memory pool for large files
    if (task_info.file_size > 100 * 1024 * 1024) { // 100MB
        suggestions.push_back("Use a memory pool allocator for better memory management with large files");
    }
    
    // Suggest pre-allocating memory for output
    if (task_info.line_count > 1000000) {
        suggestions.push_back("Pre-allocate memory for output containers to avoid repeated allocations");
    }
    
    if (suggestions.empty()) {
        suggestions.push_back("No specific code optimizations needed - current configuration is well-optimized");
    }
    
    return suggestions;
}

double OptimizationAdvisor::calculate_throughput_improvement(
    const LearningEngine::ParseTaskInfo& current_task,
    const LearningEngine::OptimizationParams& optimal_params,
    const std::shared_ptr<PredictionModel>& model) const {
    if (!model || !model->is_trained()) {
        return 0.0;
    }
    
    // Create model input for current parameters
    PredictionModel::ModelInput current_input;
    current_input.features = FeatureExtractor().extract_features(current_task);
    current_input.thread_count = current_task.thread_count;
    current_input.buffer_size = current_task.buffer_size;
    current_input.async_io_enabled = current_task.async_io_enabled;
    current_input.compression_enabled = current_task.compression_enabled;
    
    // Create model input for optimal parameters
    PredictionModel::ModelInput optimal_input;
    optimal_input.features = FeatureExtractor().extract_features(current_task);
    optimal_input.thread_count = optimal_params.recommended_thread_count;
    optimal_input.buffer_size = optimal_params.recommended_buffer_size;
    optimal_input.async_io_enabled = optimal_params.recommended_async_io;
    optimal_input.compression_enabled = optimal_params.recommended_compression;
    
    // Predict throughputs
    auto current_output = model->predict(current_input);
    auto optimal_output = model->predict(optimal_input);
    
    // Calculate improvement
    if (current_output.predicted_throughput_mb_per_sec == 0) {
        return 0.0;
    }
    
    double improvement = ((optimal_output.predicted_throughput_mb_per_sec - current_output.predicted_throughput_mb_per_sec) / 
                         current_output.predicted_throughput_mb_per_sec) * 100.0;
    
    return std::max(0.0, improvement);
}

std::vector<PredictionModel::ModelInput> OptimizationAdvisor::generate_parameter_candidates(
    const FeatureExtractor::FileFeatures& features) const {
    std::vector<PredictionModel::ModelInput> candidates;
    
    // Get constraints
    OptimizationConstraints constraints = get_constraints();
    
    // Generate thread count candidates
    std::vector<size_t> thread_candidates;
    thread_candidates.push_back(1);
    thread_candidates.push_back(constraints.max_threads / 2);
    thread_candidates.push_back(constraints.max_threads);
    thread_candidates.push_back(constraints.max_threads * 2);
    
    // Generate buffer size candidates
    std::vector<size_t> buffer_candidates;
    buffer_candidates.push_back(constraints.min_buffer_size);
    buffer_candidates.push_back(constraints.min_buffer_size * 4);
    buffer_candidates.push_back(constraints.min_buffer_size * 16);
    buffer_candidates.push_back(constraints.min_buffer_size * 64);
    buffer_candidates.push_back(constraints.max_buffer_size);
    
    // Generate async IO candidates
    std::vector<bool> async_candidates;
    if (constraints.allow_async_io) {
        async_candidates.push_back(false);
        async_candidates.push_back(true);
    } else {
        async_candidates.push_back(false);
    }
    
    // Generate compression candidates
    std::vector<bool> compression_candidates;
    if (constraints.allow_compression) {
        compression_candidates.push_back(false);
        compression_candidates.push_back(true);
    } else {
        compression_candidates.push_back(false);
    }
    
    // Generate all combinations
    for (size_t threads : thread_candidates) {
        for (size_t buffer : buffer_candidates) {
            for (bool async : async_candidates) {
                for (bool compression : compression_candidates) {
                    PredictionModel::ModelInput candidate;
                    candidate.features = features;
                    candidate.thread_count = threads;
                    candidate.buffer_size = buffer;
                    candidate.async_io_enabled = async;
                    candidate.compression_enabled = compression;
                    
                    candidates.push_back(candidate);
                }
            }
        }
    }
    
    return candidates;
}

std::pair<PredictionModel::ModelInput, PredictionModel::ModelOutput>
OptimizationAdvisor::evaluate_candidates(
    const std::vector<PredictionModel::ModelInput>& candidates,
    const std::shared_ptr<PredictionModel>& model) const {
    // Get constraints
    OptimizationConstraints constraints = get_constraints();
    
    // Predict outputs for all candidates
    std::vector<PredictionModel::ModelOutput> outputs = model->predict(candidates);
    
    // Find the best candidate that meets constraints
    size_t best_index = 0;
    double best_score = -1.0;
    
    for (size_t i = 0; i < candidates.size(); ++i) {
        const auto& input = candidates[i];
        const auto& output = outputs[i];
        
        // Check constraints
        if (input.thread_count > constraints.max_threads ||
            input.buffer_size < constraints.min_buffer_size ||
            input.buffer_size > constraints.max_buffer_size ||
            (input.async_io_enabled && !constraints.allow_async_io) ||
            (input.compression_enabled && !constraints.allow_compression) ||
            output.predicted_cpu_usage > constraints.max_cpu_usage ||
            output.predicted_memory_usage_mb > constraints.max_memory_usage) {
            continue;
        }
        
        // Calculate score (prioritize throughput, then confidence)
        double score = output.predicted_throughput_mb_per_sec * 0.8 + output.confidence_score * 0.2;
        
        if (score > best_score) {
            best_score = score;
            best_index = i;
        }
    }
    
    return {candidates[best_index], outputs[best_index]};
}

bool OptimizationAdvisor::check_constraints(
    const PredictionModel::ModelInput& input,
    const PredictionModel::ModelOutput& output) const {
    OptimizationConstraints constraints = get_constraints();
    
    return input.thread_count <= constraints.max_threads &&
           input.buffer_size >= constraints.min_buffer_size &&
           input.buffer_size <= constraints.max_buffer_size &&
           (!input.async_io_enabled || constraints.allow_async_io) &&
           (!input.compression_enabled || constraints.allow_compression) &&
           output.predicted_cpu_usage <= constraints.max_cpu_usage &&
           output.predicted_memory_usage_mb <= constraints.max_memory_usage;
}

} // namespace ml
} // namespace csv