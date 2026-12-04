#include "catalog.h"

#include <cstring>
#include <stdexcept>
#include <type_traits>

Catalog::Catalog(BufferPoolManager* bpm) : bpm_(bpm) {}

Catalog::~Catalog() {
  for (auto& entry : tables_) {
    delete entry.second->heap;
    delete entry.second;
  }
}

bool Catalog::CreateTable(const std::string& name, const Schema& schema) {
  if (tables_.find(name) != tables_.end()) return false;

  auto* info = new TableInfo{};
  info->schema = schema;
  info->heap = TableHeap::Create(bpm_);
  if (info->heap == nullptr) {
    delete info;
    return false;
  }
  info->first_page_id = info->heap->GetFirstPageID();
  tables_.emplace(name, info);
  return true;
}

TableInfo* Catalog::GetTable(const std::string& name) {
  auto it = tables_.find(name);
  return it == tables_.end() ? nullptr : it->second;
}

int Catalog::SerializeTuple(const Tuple& tuple, const Schema& schema,
                            char* out) const {
  if (tuple.size() != schema.columns.size()) {
    throw std::invalid_argument("tuple/schema column count mismatch");
  }

  int offset = 0;
  for (size_t i = 0; i < schema.columns.size(); ++i) {
    const Column& col = schema.columns[i];
    switch (col.type) {
      case TypeId::INT: {
        int32_t value = std::get<int32_t>(tuple[i]);
        std::memcpy(out + offset, &value, sizeof(value));
        offset += sizeof(value);
        break;
      }
      case TypeId::FLOAT: {
        float value = std::get<float>(tuple[i]);
        std::memcpy(out + offset, &value, sizeof(value));
        offset += sizeof(value);
        break;
      }
      case TypeId::VARCHAR: {
        const std::string& value = std::get<std::string>(tuple[i]);
        if (col.max_len != 0 && value.size() > col.max_len) {
          throw std::length_error("VARCHAR value exceeds column limit");
        }
        const uint32_t length = static_cast<uint32_t>(value.size());
        std::memcpy(out + offset, &length, sizeof(length));
        offset += sizeof(length);
        std::memcpy(out + offset, value.data(), length);
        offset += static_cast<int>(length);
        break;
      }
    }
  }
  return offset;
}

Tuple Catalog::DeserializeTuple(const char* buf, const Schema& schema) const {
  Tuple values;
  int offset = 0;
  for (const Column& col : schema.columns) {
    switch (col.type) {
      case TypeId::INT: {
        int32_t value;
        std::memcpy(&value, buf + offset, sizeof(value));
        offset += sizeof(value);
        values.emplace_back(value);
        break;
      }
      case TypeId::FLOAT: {
        float value;
        std::memcpy(&value, buf + offset, sizeof(value));
        offset += sizeof(value);
        values.emplace_back(value);
        break;
      }
      case TypeId::VARCHAR: {
        uint32_t length;
        std::memcpy(&length, buf + offset, sizeof(length));
        offset += sizeof(length);
        if (col.max_len != 0 && length > col.max_len) {
          throw std::runtime_error(
              "corrupt tuple: VARCHAR length exceeds column limit");
        }
        values.emplace_back(std::string(buf + offset, length));
        offset += static_cast<int>(length);
        break;
      }
    }
  }
  return values;
}

namespace {
std::string IndexKey(const std::string& table, const std::string& column) {
  return table + "\x1f" + column;
}
}  // namespace

bool Catalog::CreateUniqueIndex(const std::string& index_name,
                                const std::string& table_name,
                                const std::string& column_name) {
  TableInfo* table = GetTable(table_name);
  if (!table) throw std::runtime_error("unknown table: " + table_name);
  size_t column_index = table->schema.columns.size();
  for (size_t i = 0; i < table->schema.columns.size(); ++i) {
    if (table->schema.columns[i].name == column_name) {
      column_index = i;
      break;
    }
  }
  if (column_index == table->schema.columns.size()) {
    throw std::runtime_error("unknown column: " + column_name);
  }
  if (table->schema.columns[column_index].type != TypeId::INT) {
    throw std::runtime_error(
        "B+ tree indexes currently support INT columns only");
  }
  const std::string key = IndexKey(table_name, column_name);
  if (indexes_.count(key))
    throw std::runtime_error("an index already exists for this column");
  for (const auto& entry : indexes_) {
    if (entry.second->name == index_name) {
      throw std::runtime_error("index name already exists: " + index_name);
    }
  }
  auto info = std::make_unique<IndexInfo>();
  info->name = index_name;
  info->table_name = table_name;
  info->column_name = column_name;
  info->column_index = column_index;
  info->tree = std::make_unique<BPlustree>(bpm_, 64, 64);

  auto it = table->heap->Begin();
  char bytes[PAGE_SIZE];
  uint16_t length = 0;
  RID rid{};
  while (it.Next(bytes, &length, &rid)) {
    Tuple row = DeserializeTuple(bytes, table->schema);
    int32_t value = std::get<int32_t>(row[column_index]);
    if (!info->tree->Insert(value, rid))
      throw std::runtime_error(
          "cannot create UNIQUE index: duplicate key exists");
  }
  indexes_.emplace(key, std::move(info));
  return true;
}

IndexInfo* Catalog::GetIndex(const std::string& table_name,
                             const std::string& column_name) {
  auto it = indexes_.find(IndexKey(table_name, column_name));
  return it == indexes_.end() ? nullptr : it->second.get();
}
