#ifndef TYPE_INFO_H
#define TYPE_INFO_H

#include <string>
#include <vector>
#include <map>
#include <type_traits>
#include <memory>
#include <functional>

namespace csv {
namespace mapping {

class TypeInfo;
class FieldInfo;

class TypeVisitor {
public:
    virtual void visit(const TypeInfo& type_info) = 0;
    virtual void visit(const FieldInfo& field_info) = 0;
    virtual ~TypeVisitor() = default;
};

class FieldInfo {
public:
    enum class FieldType {
        UNKNOWN,
        BOOL,
        CHAR,
        INT,
        LONG,
        FLOAT,
        DOUBLE,
        STRING,
        DATE_TIME,
        BINARY,
        STRUCT,
        VECTOR,
        MAP,
        CUSTOM
    };

    FieldInfo(const std::string& name, FieldType type, const std::string& type_name = "")
        : name_(name), type_(type), type_name_(type_name) {}

    virtual ~FieldInfo() = default;

    const std::string& get_name() const { return name_; }
    FieldType get_type() const { return type_; }
    const std::string& get_type_name() const { return type_name_; }

    virtual void accept(TypeVisitor& visitor) const {
        visitor.visit(*this);
    }

    // For struct fields
    virtual const TypeInfo* get_struct_type() const { return nullptr; }

    // For vector and map fields
    virtual const TypeInfo* get_element_type() const { return nullptr; }
    virtual const TypeInfo* get_key_type() const { return nullptr; }
    virtual const TypeInfo* get_value_type() const { return nullptr; }

    // For custom fields
    virtual const std::function<std::string(const void*)>& get_serializer() const { return serializer_; }
    virtual const std::function<void(void*, const std::string&)>& get_deserializer() const { return deserializer_; }

    void set_serializer(std::function<std::string(const void*)> serializer) {
        serializer_ = std::move(serializer);
    }

    void set_deserializer(std::function<void(void*, const std::string&)> deserializer) {
        deserializer_ = std::move(deserializer);
    }

protected:
    std::string name_;
    FieldType type_;
    std::string type_name_;
    std::function<std::string(const void*)> serializer_;
    std::function<void(void*, const std::string&)> deserializer_;
};

class StructFieldInfo : public FieldInfo {
public:
    StructFieldInfo(const std::string& name, const TypeInfo* struct_type)
        : FieldInfo(name, FieldType::STRUCT, struct_type->get_type_name()), struct_type_(struct_type) {}

    const TypeInfo* get_struct_type() const override {
        return struct_type_;
    }

    void accept(TypeVisitor& visitor) const override {
        visitor.visit(*this);
        if (struct_type_) {
            struct_type_->accept(visitor);
        }
    }

private:
    const TypeInfo* struct_type_;
};

class VectorFieldInfo : public FieldInfo {
public:
    VectorFieldInfo(const std::string& name, const TypeInfo* element_type)
        : FieldInfo(name, FieldType::VECTOR, "vector<" + element_type->get_type_name() + ">"), 
          element_type_(element_type) {}

    const TypeInfo* get_element_type() const override {
        return element_type_;
    }

    void accept(TypeVisitor& visitor) const override {
        visitor.visit(*this);
        if (element_type_) {
            element_type_->accept(visitor);
        }
    }

private:
    const TypeInfo* element_type_;
};

class MapFieldInfo : public FieldInfo {
public:
    MapFieldInfo(const std::string& name, const TypeInfo* key_type, const TypeInfo* value_type)
        : FieldInfo(name, FieldType::MAP, "map<" + key_type->get_type_name() + ", " + value_type->get_type_name() + ">"),
          key_type_(key_type), value_type_(value_type) {}

    const TypeInfo* get_key_type() const override {
        return key_type_;
    }

    const TypeInfo* get_value_type() const override {
        return value_type_;
    }

    void accept(TypeVisitor& visitor) const override {
        visitor.visit(*this);
        if (key_type_) {
            key_type_->accept(visitor);
        }
        if (value_type_) {
            value_type_->accept(visitor);
        }
    }

private:
    const TypeInfo* key_type_;
    const TypeInfo* value_type_;
};

class TypeInfo {
public:
    TypeInfo(const std::string& type_name)
        : type_name_(type_name) {}

    virtual ~TypeInfo() = default;

    const std::string& get_type_name() const { return type_name_; }
    const std::vector<std::unique_ptr<FieldInfo>>& get_fields() const { return fields_; }

    void add_field(std::unique_ptr<FieldInfo> field) {
        fields_.push_back(std::move(field));
    }

    const FieldInfo* get_field(const std::string& name) const {
        for (const auto& field : fields_) {
            if (field->get_name() == name) {
                return field.get();
            }
        }
        return nullptr;
    }

    void accept(TypeVisitor& visitor) const {
        visitor.visit(*this);
        for (const auto& field : fields_) {
            field->accept(visitor);
        }
    }

    // Type registration functions
    template <typename T>
    static const TypeInfo* get_type_info();

    template <typename T>
    static void register_type(const TypeInfo* type_info);

    // Field registration functions
    template <typename Struct, typename Field>
    static void register_field(const std::string& struct_name, const std::string& field_name, Field Struct::*field_ptr);

    template <typename Struct, typename Field>
    static void register_struct_field(const std::string& struct_name, const std::string& field_name, Field Struct::*field_ptr);

    template <typename Struct, typename T>
    static void register_vector_field(const std::string& struct_name, const std::string& field_name, std::vector<T> Struct::*field_ptr);

    template <typename Struct, typename Key, typename Value>
    static void register_map_field(const std::string& struct_name, const std::string& field_name, std::map<Key, Value> Struct::*field_ptr);

    template <typename Struct>
    static void register_custom_type(const std::string& type_name,
        std::function<std::string(const Struct&)> serializer,
        std::function<void(Struct&, const std::string&)> deserializer);

private:
    std::string type_name_;
    std::vector<std::unique_ptr<FieldInfo>> fields_;

    // Type registry
    static std::map<std::string, const TypeInfo*>& get_type_registry();
};

// Type registry implementation
template <typename T>
const TypeInfo* TypeInfo::get_type_info() {
    static const std::string type_name = typeid(T).name();
    auto& registry = get_type_registry();
    auto it = registry.find(type_name);
    if (it == registry.end()) {
        throw std::runtime_error("Type not registered: " + type_name);
    }
    return it->second;
}

template <typename T>
void TypeInfo::register_type(const TypeInfo* type_info) {
    static const std::string type_name = typeid(T).name();
    auto& registry = get_type_registry();
    registry[type_name] = type_info;
}

// Type registry helper
std::map<std::string, const TypeInfo*>& TypeInfo::get_type_registry() {
    static std::map<std::string, const TypeInfo*> registry;
    return registry;
}

// Type deduction utilities
class TypeDeducer {
public:
    static FieldInfo::FieldType deduce_type(const std::string& value);
    static bool is_integer(const std::string& value);
    static bool is_float(const std::string& value);
    static bool is_date_time(const std::string& value);
    static bool is_binary(const std::string& value);
};

// Base64 encoding/decoding utilities
class Base64 {
public:
    static std::string encode(const void* data, size_t size);
    static std::vector<uint8_t> decode(const std::string& encoded);
};

} // namespace mapping
} // namespace csv

#endif // TYPE_INFO_H