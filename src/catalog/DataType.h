#ifndef DATA_TYPE_H
#define DATA_TYPE_H

#include <string>
#include <stdexcept>

enum class DataType {
  INT,
  FLOAT,
  VARCHAR,
  BOOLEAN,
  UNKNOWN
};

inline std::string dataTypeToString(DataType type) {
  switch (type) {
    case DataType::INT:     return "INT";
    case DataType::FLOAT:   return "FLOAT";
    case DataType::VARCHAR: return "VARCHAR";
    case DataType::BOOLEAN: return "BOOLEAN";
    default:                return "UNKNOWN";
  }
}

inline DataType dataTypeFromString(const std::string& type) {
  if (type == "INT")     return DataType::INT;
  if (type == "FLOAT")   return DataType::FLOAT;
  if (type == "VARCHAR") return DataType::VARCHAR;
  if (type == "BOOLEAN") return DataType::BOOLEAN;

  throw std::invalid_argument("Tipo de dato desconocido: " + type);
}

#endif

