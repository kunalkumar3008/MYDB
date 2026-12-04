#include "executor.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace {

size_t ColumnIndex(const Schema& schema, const std::string& name) {
  for (size_t i = 0; i < schema.columns.size(); ++i) {
    if (schema.columns[i].name == name) {
      return i;
    }
  }
  throw std::runtime_error("unknown column: " + name);
}

bool ExtractIntComparison(const Expr* expr, std::string& column,
                          std::string& op, int32_t& key) {
  const auto* binary = dynamic_cast<const BinaryExpr*>(expr);
  if (!binary) {
    return false;
  }

  const bool supported_op = binary->op == "=" || binary->op == "<" ||
                            binary->op == "<=" || binary->op == ">" ||
                            binary->op == ">=";
  if (!supported_op) {
    return false;
  }

  auto* lhs = dynamic_cast<const ColumnRef*>(binary->left.get());
  auto* rhs = dynamic_cast<const IntLiteral*>(binary->right.get());
  op = binary->op;

  // A literal on the left is valid too, but the comparison must be reversed.
  if (!lhs || !rhs) {
    lhs = dynamic_cast<const ColumnRef*>(binary->right.get());
    rhs = dynamic_cast<const IntLiteral*>(binary->left.get());

    if (op == "<") {
      op = ">";
    } else if (op == "<=") {
      op = ">=";
    } else if (op == ">") {
      op = "<";
    } else if (op == ">=") {
      op = "<=";
    }
  }

  if (!lhs || !rhs) {
    return false;
  }

  column = lhs->name;
  key = rhs->value;
  return true;
}

double Number(const Value& value) {
  if (const auto* integer = std::get_if<int32_t>(&value)) {
    return *integer;
  }
  if (const auto* floating = std::get_if<float>(&value)) {
    return *floating;
  }
  throw std::runtime_error("numeric value required");
}

}  // namespace

Value Executor::Evaluate(const Expr& expr, const Tuple* tuple,
                         const Schema* schema) {
  if (const auto* literal = dynamic_cast<const IntLiteral*>(&expr)) {
    return literal->value;
  }
  if (const auto* literal = dynamic_cast<const FloatLiteral*>(&expr)) {
    return literal->value;
  }
  if (const auto* literal = dynamic_cast<const StrLiteral*>(&expr)) {
    return literal->value;
  }

  if (const auto* column = dynamic_cast<const ColumnRef*>(&expr)) {
    if (!tuple || !schema) {
      throw std::runtime_error("column reference is not valid here");
    }
    return tuple->at(ColumnIndex(*schema, column->name));
  }

  if (const auto* unary = dynamic_cast<const UnaryExpr*>(&expr)) {
    const Value value = Evaluate(*unary->operand, tuple, schema);
    if (unary->op == "NOT") {
      return static_cast<int32_t>(Number(value) == 0);
    }
    const double number = Number(value);
    return unary->op == "-" ? Value(static_cast<float>(-number))
                            : Value(static_cast<float>(number));
  }

  if (const auto* binary = dynamic_cast<const BinaryExpr*>(&expr)) {
    const Value lhs = Evaluate(*binary->left, tuple, schema);
    const Value rhs = Evaluate(*binary->right, tuple, schema);

    if (binary->op == "AND") {
      return static_cast<int32_t>(Number(lhs) != 0 && Number(rhs) != 0);
    }
    if (binary->op == "OR") {
      return static_cast<int32_t>(Number(lhs) != 0 || Number(rhs) != 0);
    }

    int cmp = 0;
    if (lhs.index() == 2 && rhs.index() == 2) {
      const auto& x = std::get<std::string>(lhs);
      const auto& y = std::get<std::string>(rhs);
      cmp = x < y ? -1 : (x > y ? 1 : 0);
    } else {
      const double x = Number(lhs);
      const double y = Number(rhs);
      cmp = x < y ? -1 : (x > y ? 1 : 0);
    }

    if (binary->op == "=") {
      return static_cast<int32_t>(cmp == 0);
    }
    if (binary->op == "!=") {
      return static_cast<int32_t>(cmp != 0);
    }
    if (binary->op == "<") {
      return static_cast<int32_t>(cmp < 0);
    }
    if (binary->op == ">") {
      return static_cast<int32_t>(cmp > 0);
    }
    if (binary->op == "<=") {
      return static_cast<int32_t>(cmp <= 0);
    }
    if (binary->op == ">=") {
      return static_cast<int32_t>(cmp >= 0);
    }

    if (binary->op == "+") {
      return static_cast<float>(Number(lhs) + Number(rhs));
    }
    if (binary->op == "-") {
      return static_cast<float>(Number(lhs) - Number(rhs));
    }
    if (binary->op == "*") {
      return static_cast<float>(Number(lhs) * Number(rhs));
    }
    if (binary->op == "/") {
      const double divisor = Number(rhs);
      if (divisor == 0) {
        throw std::runtime_error("division by zero");
      }
      return static_cast<float>(Number(lhs) / divisor);
    }
  }

  throw std::runtime_error("unsupported expression");
}

bool Executor::Matches(const Expr* expression, const Tuple& tuple,
                       const Schema& schema) {
  if (!expression) {
    return true;
  }
  return Number(Evaluate(*expression, &tuple, &schema)) != 0;
}

QueryResult Executor::Execute(const ASTNode& node) {
  QueryResult r;
  try {
    // ---- CREATE TABLE ----------------------------------------------------
    if (auto p = dynamic_cast<const CreateTableStmt*>(&node)) {
      Schema schema;
      schema.table_name = p->table;
      schema.columns = p->columns;

      if (!catalog_->CreateTable(p->table, schema)) {
        throw std::runtime_error("table already exists or could not be created");
      }
      r.success = true;
      r.message = "table created";
      return r;
    }

    // ---- CREATE INDEX ----------------------------------------------------
    if (auto p = dynamic_cast<const CreateIndexStmt*>(&node)) {
      if (!p->unique) {
        throw std::runtime_error(
            "non-unique indexes are not supported yet; use CREATE UNIQUE INDEX");
      }
      catalog_->CreateUniqueIndex(p->index_name, p->table, p->column);
      r.success = true;
      r.message = "unique index created";
      return r;
    }

    // ---- INSERT ----------------------------------------------------------
    if (auto p = dynamic_cast<const InsertStmt*>(&node)) {
      TableInfo* t = catalog_->GetTable(p->table);
      if (!t) {
        throw std::runtime_error("unknown table: " + p->table);
      }
      if (p->values.size() != t->schema.columns.size()) {
        throw std::runtime_error("value count does not match schema");
      }

      Tuple row;
      for (size_t i = 0; i < p->values.size(); ++i) {
        Value v = Evaluate(*p->values[i], nullptr, nullptr);
        const Column& c = t->schema.columns[i];

        if (c.type == TypeId::INT) {
          if (!std::holds_alternative<int32_t>(v)) {
            throw std::runtime_error("INT column requires integer literal");
          }
        } else if (c.type == TypeId::FLOAT) {
          if (auto q = std::get_if<int32_t>(&v)) {
            v = static_cast<float>(*q);
          }
          if (!std::holds_alternative<float>(v)) {
            throw std::runtime_error("FLOAT column requires numeric literal");
          }
        } else if (!std::holds_alternative<std::string>(v)) {
          throw std::runtime_error("VARCHAR column requires string literal");
        }
        row.push_back(std::move(v));
      }

      // Reject the row before touching storage if it would break a UNIQUE index.
      for (const auto& entry : catalog_->GetIndexes()) {
        IndexInfo* index = entry.second.get();
        if (index->table_name != p->table) {
          continue;
        }
        RID existing{};
        if (index->tree->GetValue(std::get<int32_t>(row[index->column_index]),
                                  &existing)) {
          throw std::runtime_error("duplicate key violates UNIQUE index: " +
                                   index->name);
        }
      }

      char buf[PAGE_SIZE];
      const int n = catalog_->SerializeTuple(row, t->schema, buf);
      RID rid{};
      if (n <= 0 || n > static_cast<int>(UINT16_MAX) ||
          !t->heap->InsertTuple(buf, static_cast<uint16_t>(n), &rid)) {
        throw std::runtime_error("tuple insertion failed");
      }

      for (const auto& entry : catalog_->GetIndexes()) {
        IndexInfo* index = entry.second.get();
        if (index->table_name == p->table) {
          index->tree->Insert(std::get<int32_t>(row[index->column_index]), rid);
        }
      }

      r.success = true;
      r.message = "1 row inserted";
      return r;
    }

    // ---- SELECT ----------------------------------------------------------
    if (auto p = dynamic_cast<const SelectStmt*>(&node)) {
      TableInfo* t = catalog_->GetTable(p->table);
      if (!t) {
        throw std::runtime_error("unknown table: " + p->table);
      }

      std::vector<size_t> selected;
      if (p->columns.size() == 1 && p->columns[0] == "*") {
        for (size_t i = 0; i < t->schema.columns.size(); ++i) {
          selected.push_back(i);
        }
      } else {
        for (const auto& name : p->columns) {
          selected.push_back(ColumnIndex(t->schema, name));
        }
      }
      for (size_t i : selected) {
        r.columns.push_back(t->schema.columns[i].name);
      }

      char buf[PAGE_SIZE];
      uint16_t len = 0;
      RID rid{};

      // Applies the WHERE clause and projection to one row.
      auto emit = [&](const Tuple& row) {
        if (!Matches(p->where_clause.get(), row, t->schema)) {
          return;
        }
        Tuple projected;
        for (size_t i : selected) {
          projected.push_back(row.at(i));
        }
        r.rows.push_back(std::move(projected));
      };

      auto consume = [&](const RID& candidate) {
        if (!t->heap->GetTuple(candidate, buf, &len)) {
          return;
        }
        emit(catalog_->DeserializeTuple(buf, t->schema));
      };

      std::string indexed_column;
      std::string indexed_op;
      int32_t indexed_key = 0;
      IndexInfo* usable_index = nullptr;

      if (ExtractIntComparison(p->where_clause.get(), indexed_column,
                               indexed_op, indexed_key)) {
        usable_index = catalog_->GetIndex(p->table, indexed_column);
      }
      const bool used_index = usable_index != nullptr;

      if (usable_index) {
        if (indexed_op == "=") {
          RID found{};
          if (usable_index->tree->GetValue(indexed_key, &found)) {
            consume(found);
          }
        } else {
          int32_t low = std::numeric_limits<int32_t>::min();
          int32_t high = std::numeric_limits<int32_t>::max();
          bool empty_range = false;

          if (indexed_op == ">") {
            if (indexed_key == std::numeric_limits<int32_t>::max()) {
              empty_range = true;
            } else {
              low = indexed_key + 1;
            }
          } else if (indexed_op == ">=") {
            low = indexed_key;
          } else if (indexed_op == "<") {
            if (indexed_key == std::numeric_limits<int32_t>::min()) {
              empty_range = true;
            } else {
              high = indexed_key - 1;
            }
          } else if (indexed_op == "<=") {
            high = indexed_key;
          }

          if (!empty_range && low <= high) {
            usable_index->tree->RangeScan(
                low, high,
                [&](int32_t, const RID& candidate) { consume(candidate); });
          }
        }
      } else {
        auto it = t->heap->Begin();
        while (it.Next(buf, &len, &rid)) {
          emit(catalog_->DeserializeTuple(buf, t->schema));
        }
      }

      r.success = true;
      if (!used_index) {
        r.message = "select complete (table scan)";
      } else if (indexed_op == "=") {
        r.message = "select complete (B+ tree point lookup)";
      } else {
        r.message = "select complete (B+ tree range scan)";
      }
      return r;
    }

    // ---- UPDATE ----------------------------------------------------------
    if (auto p = dynamic_cast<const UpdateStmt*>(&node)) {
      TableInfo* t = catalog_->GetTable(p->table);
      if (!t) {
        throw std::runtime_error("unknown table: " + p->table);
      }

      struct PendingUpdate {
        RID rid;
        Tuple row;
      };
      std::vector<PendingUpdate> updates;

      auto it = t->heap->Begin();
      char buf[PAGE_SIZE];
      uint16_t len = 0;
      RID rid{};

      while (it.Next(buf, &len, &rid)) {
        Tuple row = catalog_->DeserializeTuple(buf, t->schema);
        if (!Matches(p->where_clause.get(), row, t->schema)) {
          continue;
        }

        Tuple changed = row;
        for (const auto& assignment : p->assignments) {
          const size_t index = ColumnIndex(t->schema, assignment.first);
          Value value = Evaluate(*assignment.second, &row, &t->schema);
          const Column& column = t->schema.columns[index];

          if (column.type == TypeId::INT &&
              !std::holds_alternative<int32_t>(value)) {
            throw std::runtime_error("INT column requires integer value");
          }

          if (column.type == TypeId::FLOAT) {
            if (auto integer = std::get_if<int32_t>(&value)) {
              value = static_cast<float>(*integer);
            }
            if (!std::holds_alternative<float>(value)) {
              throw std::runtime_error("FLOAT column requires numeric value");
            }
          }

          if (column.type == TypeId::VARCHAR) {
            auto string = std::get_if<std::string>(&value);
            if (!string) {
              throw std::runtime_error("VARCHAR column requires string value");
            }
            if (column.max_len && string->size() > column.max_len) {
              throw std::runtime_error("VARCHAR value exceeds column limit");
            }
          }

          changed[index] = std::move(value);
        }
        updates.push_back({rid, std::move(changed)});
      }

      // Apply after scanning so deleting records cannot invalidate the heap
      // iterator.
      for (auto& update : updates) {
        char old_bytes[PAGE_SIZE];
        uint16_t old_len = 0;
        if (!t->heap->GetTuple(update.rid, old_bytes, &old_len)) {
          throw std::runtime_error("updated tuple disappeared");
        }
        Tuple old_row = catalog_->DeserializeTuple(old_bytes, t->schema);

        // Check UNIQUE constraints before modifying anything.
        for (const auto& entry : catalog_->GetIndexes()) {
          IndexInfo* index = entry.second.get();
          if (index->table_name != p->table) {
            continue;
          }
          const int32_t old_key =
              std::get<int32_t>(old_row[index->column_index]);
          const int32_t new_key =
              std::get<int32_t>(update.row[index->column_index]);
          if (old_key != new_key) {
            RID conflict{};
            if (index->tree->GetValue(new_key, &conflict) &&
                !(conflict == update.rid)) {
              throw std::runtime_error("duplicate key violates UNIQUE index: " +
                                       index->name);
            }
          }
        }

        if (!t->heap->DeleteTuple(update.rid)) {
          throw std::runtime_error("failed to replace updated tuple");
        }
        for (const auto& entry : catalog_->GetIndexes()) {
          IndexInfo* index = entry.second.get();
          if (index->table_name != p->table) {
            continue;
          }
          index->tree->Delete(std::get<int32_t>(old_row[index->column_index]));
        }

        const int bytes = catalog_->SerializeTuple(update.row, t->schema, buf);
        RID new_rid{};
        if (bytes <= 0 || bytes > static_cast<int>(UINT16_MAX) ||
            !t->heap->InsertTuple(buf, static_cast<uint16_t>(bytes),
                                  &new_rid)) {
          throw std::runtime_error("failed to insert updated tuple");
        }
        for (const auto& entry : catalog_->GetIndexes()) {
          IndexInfo* index = entry.second.get();
          if (index->table_name == p->table) {
            index->tree->Insert(
                std::get<int32_t>(update.row[index->column_index]), new_rid);
          }
        }
      }

      r.success = true;
      r.message = std::to_string(updates.size()) + " rows updated";
      return r;
    }

    // ---- DELETE ----------------------------------------------------------
    if (auto p = dynamic_cast<const DeleteStmt*>(&node)) {
      TableInfo* t = catalog_->GetTable(p->table);
      if (!t) {
        throw std::runtime_error("unknown table: " + p->table);
      }

      auto it = t->heap->Begin();
      char buf[PAGE_SIZE];
      uint16_t len = 0;
      RID rid{};
      size_t count = 0;

      while (it.Next(buf, &len, &rid)) {
        Tuple row = catalog_->DeserializeTuple(buf, t->schema);
        if (!Matches(p->where_clause.get(), row, t->schema)) {
          continue;
        }

        for (const auto& entry : catalog_->GetIndexes()) {
          IndexInfo* index = entry.second.get();
          if (index->table_name == p->table) {
            index->tree->Delete(std::get<int32_t>(row[index->column_index]));
          }
        }
        if (t->heap->DeleteTuple(rid)) {
          ++count;
        }
      }

      r.success = true;
      r.message = std::to_string(count) + " rows deleted";
      return r;
    }

    throw std::runtime_error("statement type is not executable yet");
  } catch (const std::exception& e) {
    r.success = false;
    r.message = e.what();
    return r;
  }
}
