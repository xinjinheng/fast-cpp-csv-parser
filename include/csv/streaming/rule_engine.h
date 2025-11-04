#ifndef RULE_ENGINE_H
#define RULE_ENGINE_H

#include <string>
#include <vector>
#include <map>
#include <functional>
#include <regex>
#include <memory>
#include <mutex>
#include <variant>

namespace csv {
namespace streaming {

class RuleEngine {
public:
    enum class RuleType {
        REGEX,
        RANGE,
        CROSS_FIELD,
        CUSTOM,
        REQUIRED,
        UNIQUE,
        TYPE_CHECK
    };

    struct Rule {
        std::string name;
        RuleType type;
        std::string field_name;
        std::string expression;
        std::string error_message;
        std::map<std::string, std::string> parameters;
        std::function<bool(const std::vector<std::string>&)> custom_func;
    };

    struct ValidationResult {
        bool is_valid;
        std::vector<std::string> errors;
    };

    RuleEngine();
    ~RuleEngine() = default;

    // Add a rule
    void add_rule(const Rule& rule);

    // Remove a rule by name
    void remove_rule(const std::string& rule_name);

    // Update an existing rule
    void update_rule(const Rule& rule);

    // Clear all rules
    void clear_rules();

    // Get all rules
    std::vector<Rule> get_rules() const;

    // Validate a record against all rules
    bool validate(const std::vector<std::string>& record, std::vector<std::string>& errors) const;

    // Validate a record against all rules (returns detailed result)
    ValidationResult validate(const std::vector<std::string>& record) const;

    // Update the schema (field names)
    void update_schema(const std::vector<std::string>& schema);

    // Get current schema
    std::vector<std::string> get_schema() const;

    // Load rules from JSON string
    void load_rules_from_json(const std::string& json_str);

    // Load rules from file
    void load_rules_from_file(const std::string& file_path);

    // Export rules to JSON string
    std::string export_rules_to_json() const;

    // Export rules to file
    void export_rules_to_file(const std::string& file_path) const;

private:
    // Internal validation functions for each rule type
    bool validate_regex(const Rule& rule, const std::string& value) const;
    bool validate_range(const Rule& rule, const std::string& value) const;
    bool validate_cross_field(const Rule& rule, const std::vector<std::string>& record) const;
    bool validate_custom(const Rule& rule, const std::vector<std::string>& record) const;
    bool validate_required(const Rule& rule, const std::string& value) const;
    bool validate_unique(const Rule& rule, const std::string& value) const;
    bool validate_type_check(const Rule& rule, const std::string& value) const;

    // Get field index by name
    std::optional<size_t> get_field_index(const std::string& field_name) const;

    // Parse rule expression into components
    std::vector<std::string> parse_expression(const std::string& expression) const;

    // Evaluate a cross-field expression
    bool evaluate_expression(const std::string& expression, const std::vector<std::string>& record) const;

    // Check if a value is of a specific type
    bool is_type(const std::string& value, const std::string& type) const;

    std::vector<std::string> schema_;
    std::map<std::string, size_t> field_indices_;
    std::map<std::string, Rule> rules_;
    mutable std::mutex rules_mutex_;
    mutable std::mutex schema_mutex_;

    // Track unique values for UNIQUE rules
    mutable std::map<std::string, std::unordered_set<std::string>> unique_values_;
    mutable std::mutex unique_values_mutex_;
};

class RuleEngineException : public std::runtime_error {
public:
    explicit RuleEngineException(const std::string& message)
        : std::runtime_error(message) {}
};

} // namespace streaming
} // namespace csv

#endif // RULE_ENGINE_H