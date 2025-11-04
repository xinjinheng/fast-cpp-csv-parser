#include "csv/streaming/rule_engine.h"
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/algorithm/string.hpp>
#include <boost/lexical_cast.hpp>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <unordered_set>
#include <algorithm>

namespace csv {
namespace streaming {

RuleEngine::RuleEngine() {
}

void RuleEngine::add_rule(const Rule& rule) {
    std::lock_guard<std::mutex> lock(rules_mutex_);
    rules_[rule.name] = rule;
}

void RuleEngine::remove_rule(const std::string& rule_name) {
    std::lock_guard<std::mutex> lock(rules_mutex_);
    rules_.erase(rule_name);
}

void RuleEngine::update_rule(const Rule& rule) {
    std::lock_guard<std::mutex> lock(rules_mutex_);
    rules_[rule.name] = rule;
}

void RuleEngine::clear_rules() {
    std::lock_guard<std::mutex> lock(rules_mutex_);
    rules_.clear();
}

std::vector<Rule> RuleEngine::get_rules() const {
    std::lock_guard<std::mutex> lock(rules_mutex_);
    std::vector<Rule> result;
    for (const auto& pair : rules_) {
        result.push_back(pair.second);
    }
    return result;
}

bool RuleEngine::validate(const std::vector<std::string>& record, std::vector<std::string>& errors) const {
    bool is_valid = true;
    std::lock_guard<std::mutex> lock(rules_mutex_);

    for (const auto& pair : rules_) {
        const Rule& rule = pair.second;
        std::optional<size_t> field_index = get_field_index(rule.field_name);

        if (!field_index) {
            // Field not found in schema
            errors.push_back(rule.error_message + " (field not found)");
            is_valid = false;
            continue;
        }

        if (field_index.value() >= record.size()) {
            // Record has fewer fields than expected
            errors.push_back(rule.error_message + " (missing field)");
            is_valid = false;
            continue;
        }

        const std::string& value = record[field_index.value()];
        bool rule_passed = false;

        switch (rule.type) {
            case RuleType::REGEX:
                rule_passed = validate_regex(rule, value);
                break;
            case RuleType::RANGE:
                rule_passed = validate_range(rule, value);
                break;
            case RuleType::CROSS_FIELD:
                rule_passed = validate_cross_field(rule, record);
                break;
            case RuleType::CUSTOM:
                rule_passed = validate_custom(rule, record);
                break;
            case RuleType::REQUIRED:
                rule_passed = validate_required(rule, value);
                break;
            case RuleType::UNIQUE:
                rule_passed = validate_unique(rule, value);
                break;
            case RuleType::TYPE_CHECK:
                rule_passed = validate_type_check(rule, value);
                break;
            default:
                errors.push_back("Unknown rule type: " + std::to_string(static_cast<int>(rule.type)));
                is_valid = false;
                continue;
        }

        if (!rule_passed) {
            errors.push_back(rule.error_message);
            is_valid = false;
        }
    }

    return is_valid;
}

RuleEngine::ValidationResult RuleEngine::validate(const std::vector<std::string>& record) const {
    ValidationResult result;
    result.is_valid = validate(record, result.errors);
    return result;
}

void RuleEngine::update_schema(const std::vector<std::string>& schema) {
    std::lock_guard<std::mutex> lock(schema_mutex_);
    schema_ = schema;

    // Update field indices map
    field_indices_.clear();
    for (size_t i = 0; i < schema.size(); ++i) {
        field_indices_[schema[i]] = i;
    }
}

std::vector<std::string> RuleEngine::get_schema() const {
    std::lock_guard<std::mutex> lock(schema_mutex_);
    return schema_;
}

bool RuleEngine::validate_regex(const Rule& rule, const std::string& value) const {
    if (rule.expression.empty()) {
        return true; // Empty regex matches everything
    }

    try {
        std::regex re(rule.expression);
        return std::regex_match(value, re);
    } catch (const std::regex_error& e) {
        throw RuleEngineException("Invalid regex for rule " + rule.name + ": " + e.what());
    }
}

bool RuleEngine::validate_range(const Rule& rule, const std::string& value) const {
    if (value.empty()) {
        return true; // Empty value passes range check (use REQUIRED rule to enforce presence)
    }

    double num_value;
    try {
        num_value = boost::lexical_cast<double>(value);
    } catch (const boost::bad_lexical_cast& e) {
        return false; // Value is not a number
    }

    auto min_it = rule.parameters.find("min");
    auto max_it = rule.parameters.find("max");
    auto min_inclusive_it = rule.parameters.find("min_inclusive");
    auto max_inclusive_it = rule.parameters.find("max_inclusive");

    bool min_inclusive = min_inclusive_it != rule.parameters.end() && min_inclusive_it->second == "true";
    bool max_inclusive = max_inclusive_it != rule.parameters.end() && max_inclusive_it->second == "true";

    if (min_it != rule.parameters.end()) {
        double min_value = boost::lexical_cast<double>(min_it->second);
        if (min_inclusive && num_value < min_value) {
            return false;
        } else if (!min_inclusive && num_value <= min_value) {
            return false;
        }
    }

    if (max_it != rule.parameters.end()) {
        double max_value = boost::lexical_cast<double>(max_it->second);
        if (max_inclusive && num_value > max_value) {
            return false;
        } else if (!max_inclusive && num_value >= max_value) {
            return false;
        }
    }

    return true;
}

bool RuleEngine::validate_cross_field(const Rule& rule, const std::vector<std::string>& record) const {
    if (rule.expression.empty()) {
        return true;
    }

    try {
        return evaluate_expression(rule.expression, record);
    } catch (const std::exception& e) {
        throw RuleEngineException("Error evaluating cross-field expression for rule " + rule.name + ": " + e.what());
    }
}

bool RuleEngine::validate_custom(const Rule& rule, const std::vector<std::string>& record) const {
    if (rule.custom_func) {
        return rule.custom_func(record);
    }
    return true; // No custom function, rule passes
}

bool RuleEngine::validate_required(const Rule& rule, const std::string& value) const {
    return !value.empty();
}

bool RuleEngine::validate_unique(const Rule& rule, const std::string& value) const {
    if (value.empty()) {
        return true; // Empty values are not checked for uniqueness
    }

    std::lock_guard<std::mutex> lock(unique_values_mutex_);
    auto& values_set = unique_values_[rule.field_name];

    // Check if value already exists
    if (values_set.find(value) != values_set.end()) {
        return false;
    }

    // Add value to set
    values_set.insert(value);
    return true;
}

bool RuleEngine::validate_type_check(const Rule& rule, const std::string& value) const {
    if (value.empty()) {
        return true; // Empty values pass type check
    }

    auto type_it = rule.parameters.find("type");
    if (type_it == rule.parameters.end()) {
        return true; // No type specified, rule passes
    }

    return is_type(value, type_it->second);
}

std::optional<size_t> RuleEngine::get_field_index(const std::string& field_name) const {
    std::lock_guard<std::mutex> lock(schema_mutex_);
    auto it = field_indices_.find(field_name);
    if (it != field_indices_.end()) {
        return it->second;
    }
    return std::nullopt;
}

bool RuleEngine::is_type(const std::string& value, const std::string& type) const {
    if (type == "integer" || type == "int") {
        try {
            boost::lexical_cast<long long>(value);
            return true;
        } catch (...) {
            return false;
        }
    } else if (type == "float" || type == "double" || type == "number") {
        try {
            boost::lexical_cast<double>(value);
            return true;
        } catch (...) {
            return false;
        }
    } else if (type == "boolean" || type == "bool") {
        return value == "true" || value == "false" ||
               value == "True" || value == "False" ||
               value == "TRUE" || value == "FALSE";
    } else if (type == "date" || type == "datetime") {
        // Simple date format check (YYYY-MM-DD)
        if (value.size() >= 10 && value[4] == '-' && value[7] == '-') {
            try {
                int year = boost::lexical_cast<int>(value.substr(0, 4));
                int month = boost::lexical_cast<int>(value.substr(5, 2));
                int day = boost::lexical_cast<int>(value.substr(8, 2));
                return year >= 1900 && year <= 2100 &&
                       month >= 1 && month <= 12 &&
                       day >= 1 && day <= 31;
            } catch (...) {
                return false;
            }
        }
        return false;
    } else if (type == "email") {
        std::regex email_re("^[a-zA-Z0-9._%+-]+@[a-zA-Z0-9.-]+\\.[a-zA-Z]{2,}$");
        return std::regex_match(value, email_re);
    } else if (type == "url") {
        std::regex url_re("^https?:\\/\\/[^"]+$");
        return std::regex_match(value, url_re);
    }

    // Unknown type, assume true
    return true;
}

std::vector<std::string> RuleEngine::parse_expression(const std::string& expression) const {
    std::vector<std::string> tokens;
    std::string current_token;
    bool in_quotes = false;
    char quote_char = '"';

    for (char c : expression) {
        if (c == '"' || c == '\'') {
            if (in_quotes && c == quote_char) {
                in_quotes = false;
                current_token += c;
                tokens.push_back(current_token);
                current_token.clear();
            } else if (!in_quotes) {
                if (!current_token.empty()) {
                    tokens.push_back(current_token);
                    current_token.clear();
                }
                in_quotes = true;
                quote_char = c;
                current_token += c;
            } else {
                current_token += c;
            }
        } else if (!in_quotes && (c == ' ' || c == '+' || c == '-' || c == '*' || c == '/' ||
                                 c == '=' || c == '!' || c == '<' || c == '>' || c == '(' || c == ')')) {
            if (!current_token.empty()) {
                tokens.push_back(current_token);
                current_token.clear();
            }
            tokens.push_back(std::string(1, c));
        } else {
            current_token += c;
        }
    }

    if (!current_token.empty()) {
        tokens.push_back(current_token);
    }

    return tokens;
}

bool RuleEngine::evaluate_expression(const std::string& expression, const std::vector<std::string>& record) const {
    // This is a simple recursive descent parser for basic expressions
    // Supports: field references (e.g., $field1), comparisons (==, !=, <, >, <=, >=),
    // logical operators (&&, ||), and parentheses

    std::vector<std::string> tokens = parse_expression(expression);
    if (tokens.empty()) {
        return true;
    }

    // Token iterator
    auto it = tokens.begin();

    // Evaluate expression
    bool result = evaluate_or_expression(it, tokens.end(), record);

    // Check if there are remaining tokens
    if (it != tokens.end()) {
        throw std::runtime_error("Unexpected tokens at end of expression: " + *it);
    }

    return result;
}

bool RuleEngine::evaluate_or_expression(std::vector<std::string>::iterator& it, 
                                        const std::vector<std::string>::iterator& end, 
                                        const std::vector<std::string>& record) const {
    bool result = evaluate_and_expression(it, end, record);

    while (it != end && (*it == "||" || *it == "or")) {
        ++it;
        bool right = evaluate_and_expression(it, end, record);
        result = result || right;
    }

    return result;
}

bool RuleEngine::evaluate_and_expression(std::vector<std::string>::iterator& it, 
                                         const std::vector<std::string>::iterator& end, 
                                         const std::vector<std::string>& record) const {
    bool result = evaluate_comparison(it, end, record);

    while (it != end && (*it == "&&" || *it == "and")) {
        ++it;
        bool right = evaluate_comparison(it, end, record);
        result = result && right;
    }

    return result;
}

bool RuleEngine::evaluate_comparison(std::vector<std::string>::iterator& it, 
                                     const std::vector<std::string>::iterator& end, 
                                     const std::vector<std::string>& record) const {
    bool result = evaluate_primary(it, end, record);

    while (it != end) {
        if (*it == "==" || *it == "!=" || *it == "<" || *it == ">" || *it == "<=" || *it == ">=") {
            std::string op = *it;
            ++it;
            bool right = evaluate_primary(it, end, record);

            // Compare the two values
            if (op == "==") {
                result = result == right;
            } else if (op == "!=") {
                result = result != right;
            } else if (op == "<") {
                result = result < right;
            } else if (op == ">") {
                result = result > right;
            } else if (op == "<=") {
                result = result <= right;
            } else if (op == ">=") {
                result = result >= right;
            }
        } else {
            break;
        }
    }

    return result;
}

bool RuleEngine::evaluate_primary(std::vector<std::string>::iterator& it, 
                                  const std::vector<std::string>::iterator& end, 
                                  const std::vector<std::string>& record) const {
    if (it == end) {
        throw std::runtime_error("Unexpected end of expression");
    }

    const std::string& token = *it;

    if (token == "(") {
        ++it;
        bool result = evaluate_or_expression(it, end, record);
        if (it == end || *it != ")") {
            throw std::runtime_error("Missing closing parenthesis");
        }
        ++it;
        return result;
    } else if (token == "!") {
        ++it;
        bool result = evaluate_primary(it, end, record);
        return !result;
    } else if (token == "true" || token == "True" || token == "TRUE") {
        ++it;
        return true;
    } else if (token == "false" || token == "False" || token == "FALSE") {
        ++it;
        return false;
    } else if (token.starts_with('$')) {
        // Field reference
        std::string field_name = token.substr(1);
        std::optional<size_t> field_index = get_field_index(field_name);

        if (!field_index || field_index.value() >= record.size()) {
            throw std::runtime_error("Invalid field reference: " + field_name);
        }

        const std::string& value = record[field_index.value()];
        ++it;

        // Try to convert to boolean
        if (value == "true" || value == "True" || value == "TRUE") {
            return true;
        } else if (value == "false" || value == "False" || value == "FALSE") {
            return false;
        }

        // Try to convert to number
        try {
            double num = boost::lexical_cast<double>(value);
            return num != 0;
        } catch (...) {
            // If not a number, non-empty string is true
            return !value.empty();
        }
    } else if ((token.starts_with('"') && token.ends_with('"')) ||
               (token.starts_with('\'') && token.ends_with('\''))) {
        // String literal
        std::string str_value = token.substr(1, token.size() - 2);
        ++it;
        return !str_value.empty();
    } else {
        // Try to parse as number
        try {
            double num = boost::lexical_cast<double>(token);
            ++it;
            return num != 0;
        } catch (...) {
            throw std::runtime_error("Invalid token in expression: " + token);
        }
    }
}

void RuleEngine::load_rules_from_json(const std::string& json_str) {
    try {
        std::istringstream iss(json_str);
        boost::property_tree::ptree pt;
        boost::property_tree::json_parser::read_json(iss, pt);

        std::vector<Rule> new_rules;

        for (const auto& rule_node : pt.get_child("rules")) {
            const boost::property_tree::ptree& rule_pt = rule_node.second;
            Rule rule;

            rule.name = rule_pt.get<std::string>("name");
            std::string type_str = rule_pt.get<std::string>("type");

            if (type_str == "regex") {
                rule.type = RuleType::REGEX;
            } else if (type_str == "range") {
                rule.type = RuleType::RANGE;
            } else if (type_str == "cross_field") {
                rule.type = RuleType::CROSS_FIELD;
            } else if (type_str == "custom") {
                rule.type = RuleType::CUSTOM;
            } else if (type_str == "required") {
                rule.type = RuleType::REQUIRED;
            } else if (type_str == "unique") {
                rule.type = RuleType::UNIQUE;
            } else if (type_str == "type_check") {
                rule.type = RuleType::TYPE_CHECK;
            } else {
                throw RuleEngineException("Unknown rule type: " + type_str);
            }

            rule.field_name = rule_pt.get<std::string>("field_name");
            rule.expression = rule_pt.get<std::string>("expression", "");
            rule.error_message = rule_pt.get<std::string>("error_message", "Validation failed");

            // Load parameters
            if (rule_pt.count("parameters")) {
                for (const auto& param_node : rule_pt.get_child("parameters")) {
                    rule.parameters[param_node.first] = param_node.second.get_value<std::string>();
                }
            }

            new_rules.push_back(rule);
        }

        // Replace all rules with the new ones
        std::lock_guard<std::mutex> lock(rules_mutex_);
        rules_.clear();
        for (const auto& rule : new_rules) {
            rules_[rule.name] = rule;
        }
    } catch (const std::exception& e) {
        throw RuleEngineException("Failed to load rules from JSON: " + std::string(e.what()));
    }
}

void RuleEngine::load_rules_from_file(const std::string& file_path) {
    std::ifstream file(file_path);
    if (!file.is_open()) {
        throw RuleEngineException("Failed to open rules file: " + file_path);
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    file.close();

    load_rules_from_json(buffer.str());
}

std::string RuleEngine::export_rules_to_json() const {
    std::lock_guard<std::mutex> lock(rules_mutex_);
    boost::property_tree::ptree pt;
    boost::property_tree::ptree rules_array;

    for (const auto& pair : rules_) {
        const Rule& rule = pair.second;
        boost::property_tree::ptree rule_pt;

        rule_pt.put("name", rule.name);

        switch (rule.type) {
            case RuleType::REGEX:
                rule_pt.put("type", "regex");
                break;
            case RuleType::RANGE:
                rule_pt.put("type", "range");
                break;
            case RuleType::CROSS_FIELD:
                rule_pt.put("type", "cross_field");
                break;
            case RuleType::CUSTOM:
                rule_pt.put("type", "custom");
                break;
            case RuleType::REQUIRED:
                rule_pt.put("type", "required");
                break;
            case RuleType::UNIQUE:
                rule_pt.put("type", "unique");
                break;
            case RuleType::TYPE_CHECK:
                rule_pt.put("type", "type_check");
                break;
            default:
                rule_pt.put("type", "unknown");
                break;
        }

        rule_pt.put("field_name", rule.field_name);
        rule_pt.put("expression", rule.expression);
        rule_pt.put("error_message", rule.error_message);

        // Add parameters
        if (!rule.parameters.empty()) {
            boost::property_tree::ptree params_pt;
            for (const auto& param : rule.parameters) {
                params_pt.put(param.first, param.second);
            }
            rule_pt.add_child("parameters", params_pt);
        }

        rules_array.push_back(std::make_pair("", rule_pt));
    }

    pt.add_child("rules", rules_array);

    std::ostringstream oss;
    boost::property_tree::json_parser::write_json(oss, pt, true);
    return oss.str();
}

void RuleEngine::export_rules_to_file(const std::string& file_path) const {
    std::string json_str = export_rules_to_json();
    std::ofstream file(file_path);
    if (!file.is_open()) {
        throw RuleEngineException("Failed to open file for writing: " + file_path);
    }

    file << json_str;
    file.close();
}

} // namespace streaming
} // namespace csv