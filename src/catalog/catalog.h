#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include "../index/btree.h"
#include "../storage/table_heap.h"

enum class TypeId { INT, FLOAT, VARCHAR };
struct Column {
  std::string name;
  TypeId type;
  uint32_t max_len = 0;
};
struct Schema {
  std::string table_name;
  std::vector<Column> columns;
};

using Value = std::variant<int32_t, float, std::string>;
using Tuple = std::vector<Value>;

struct TableInfo {
  Schema schema;
  TableHeap* heap;
  page_id_t first_page_id;
};
struct IndexInfo {
  std::string name;
  std::string table_name;
  std::string column_name;
  size_t column_index;
  std::unique_ptr<BPlustree> tree;
};
class Catalog {
 public:
  explicit Catalog(BufferPoolManager* bpm);
  ~Catalog();
  bool CreateTable(const std::string& name, const Schema& schema);
  TableInfo* GetTable(const std::string& name);
  bool CreateUniqueIndex(const std::string& index_name,
                         const std::string& table_name,
                         const std::string& column_name);
  IndexInfo* GetIndex(const std::string& table_name,
                      const std::string& column_name);
  const std::unordered_map<std::string, std::unique_ptr<IndexInfo>>&
  GetIndexes() const {
    return indexes_;
  }
  int SerializeTuple(const Tuple& t, const Schema& s, char* out) const;
  Tuple DeserializeTuple(const char* buf, const Schema& s) const;

 private:
  BufferPoolManager* bpm_;
  std::unordered_map<std::string, TableInfo*> tables_;
  std::unordered_map<std::string, std::unique_ptr<IndexInfo>> indexes_;
};
