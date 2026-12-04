#pragma once
#include <memory>
#include <string>
#include <vector>

#include "../catalog/catalog.h"
#include "../parser/ast.h"

struct QueryResult {
  bool success = false;
  std::string message;
  std::vector<std::string> columns;
  std::vector<Tuple> rows;
};

class Executor {
 public:
  explicit Executor(Catalog* catalog) : catalog_(catalog) {}
  QueryResult Execute(const ASTNode& statement);

 private:
  Catalog* catalog_;
  Value Evaluate(const Expr& expr, const Tuple* tuple, const Schema* schema);
  bool Matches(const Expr* predicate, const Tuple& tuple, const Schema& schema);
};
