#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../catalog/catalog.h"

enum class TokenType {
  // SQL keywords.
  SELECT,
  INSERT,
  INTO,
  VALUES,
  FROM,
  WHERE,
  CREATE,
  TABLE,
  DELETE,
  UPDATE,
  SET,
  AND,
  OR,
  NOT,
  INT_TYPE,
  VARCHAR_TYPE,
  FLOAT_TYPE,
  INDEX,
  ON,
  UNIQUE,

  // Literal values.
  INTEGER,
  STRING,
  FLOAT_LIT,

  // Names used for tables and columns.
  IDENTIFIER,

  // Operators.
  EQ,
  NEQ,
  LT,
  GT,
  LEQ,
  GEQ,
  PLUS,
  MINUS,
  STAR,
  SLASH,

  // Punctuation and end-of-input markers.
  LPAREN,
  RPAREN,
  COMMA,
  SEMICOLON,
  DOT,
  END_OF_INPUT,
  ERROR
};

const char* TokenTypeName(TokenType type);

struct Token {
  TokenType type;
  std::string value;
  int line;
};

// Base class for parsed statements.
struct ASTNode {
  virtual ~ASTNode() = default;
};

struct Expr {
  virtual ~Expr() = default;
};

// Expression nodes used in WHERE clauses and values.
struct ColumnRef : Expr {
  std::string name;
  explicit ColumnRef(std::string n) : name(std::move(n)) {}
};

struct IntLiteral : Expr {
  int32_t value;
  explicit IntLiteral(int32_t v) : value(v) {}
};

struct FloatLiteral : Expr {
  float value;
  explicit FloatLiteral(float v) : value(v) {}
};

struct StrLiteral : Expr {
  std::string value;
  explicit StrLiteral(std::string v) : value(std::move(v)) {}
};

// Represents arithmetic, comparison, and logical binary expressions.
struct BinaryExpr : Expr {
  std::string op;
  std::unique_ptr<Expr> left;
  std::unique_ptr<Expr> right;

  BinaryExpr(std::string o, std::unique_ptr<Expr> l, std::unique_ptr<Expr> r)
      : op(std::move(o)), left(std::move(l)), right(std::move(r)) {}
};

struct UnaryExpr : Expr {
  std::string op;
  std::unique_ptr<Expr> operand;

  UnaryExpr(std::string o, std::unique_ptr<Expr> e)
      : op(std::move(o)), operand(std::move(e)) {}
};

// SQL statement nodes.
struct SelectStmt : ASTNode {
  std::vector<std::string> columns;
  std::string table;
  std::unique_ptr<Expr> where_clause;
};

struct InsertStmt : ASTNode {
  std::string table;
  std::vector<std::unique_ptr<Expr>> values;
};

struct CreateTableStmt : ASTNode {
  std::string table;
  std::vector<Column> columns;
};

struct CreateIndexStmt : ASTNode {
  std::string index_name;
  std::string table;
  std::string column;
  bool unique = false;
};

struct DeleteStmt : ASTNode {
  std::string table;
  std::unique_ptr<Expr> where_clause;
};

struct UpdateStmt : ASTNode {
  std::string table;
  std::vector<std::pair<std::string, std::unique_ptr<Expr>>> assignments;
  std::unique_ptr<Expr> where_clause;
};
