#include "parser.h"

#include <cstdlib>
#include <limits>
#include <utility>

Parser::Parser(std::vector<Token> tokens)
    : tokens_(std::move(tokens)), pos_(0) {
  if (tokens_.empty() || tokens_.back().type != TokenType::END_OF_INPUT) {
    tokens_.push_back({TokenType::END_OF_INPUT, "",
                       tokens_.empty() ? 1 : tokens_.back().line});
  }
}

const Token& Parser::Peek(int offset) const {
  if (offset < 0) {
    return tokens_.front();
  }

  const size_t position = pos_ + static_cast<size_t>(offset);
  return tokens_[position < tokens_.size() ? position : tokens_.size() - 1];
}
const Token& Parser::Advance() {
  const Token& token = Peek();
  if (token.type != TokenType::END_OF_INPUT) {
    ++pos_;
  }
  return token;
}
bool Parser::Check(TokenType type) const { return Peek().type == type; }

bool Parser::Match(TokenType type) {
  if (!Check(type)) {
    return false;
  }
  Advance();
  return true;
}
const Token& Parser::Expect(TokenType t, const std::string& what) {
  if (!Check(t)) {
    Error("expected " + what + ", got " + TokenTypeName(Peek().type));
  }
  return Advance();
}
[[noreturn]] void Parser::Error(const std::string& msg) const {
  throw ParseError("line " + std::to_string(Peek().line) + ": " + msg);
}

std::unique_ptr<ASTNode> Parser::Parse() {
  auto statement = ParseStatement();
  Match(TokenType::SEMICOLON);
  if (!Check(TokenType::END_OF_INPUT)) {
    Error("unexpected token after statement: " + Peek().value);
  }
  return statement;
}
std::unique_ptr<ASTNode> Parser::ParseStatement() {
  switch (Peek().type) {
    case TokenType::SELECT:
      return ParseSelect();
    case TokenType::INSERT:
      return ParseInsert();
    case TokenType::CREATE:
      return ParseCreate();
    case TokenType::DELETE:
      return ParseDelete();
    case TokenType::UPDATE:
      return ParseUpdate();
    default:
      Error("expected SQL statement");
  }
}

std::unique_ptr<ASTNode> Parser::ParseSelect() {
  Expect(TokenType::SELECT, "SELECT");
  auto stmt = std::make_unique<SelectStmt>();
  do {
    if (Match(TokenType::STAR))
      stmt->columns.emplace_back("*");
    else
      stmt->columns.push_back(
          Expect(TokenType::IDENTIFIER, "column name").value);
  } while (Match(TokenType::COMMA));
  Expect(TokenType::FROM, "FROM");
  stmt->table = Expect(TokenType::IDENTIFIER, "table name").value;
  if (Match(TokenType::WHERE)) stmt->where_clause = ParseExpression();
  return stmt;
}
std::unique_ptr<ASTNode> Parser::ParseInsert() {
  Expect(TokenType::INSERT, "INSERT");
  Expect(TokenType::INTO, "INTO");
  auto stmt = std::make_unique<InsertStmt>();
  stmt->table = Expect(TokenType::IDENTIFIER, "table name").value;
  Expect(TokenType::VALUES, "VALUES");
  Expect(TokenType::LPAREN, "'('");
  if (!Check(TokenType::RPAREN)) {
    do {
      stmt->values.push_back(ParseExpression());
    } while (Match(TokenType::COMMA));
  }
  Expect(TokenType::RPAREN, "')'");
  return stmt;
}
Column Parser::ParseColumnDef() {
  Column col;
  col.name = Expect(TokenType::IDENTIFIER, "column name").value;
  if (Match(TokenType::INT_TYPE))
    col.type = TypeId::INT;
  else if (Match(TokenType::FLOAT_TYPE))
    col.type = TypeId::FLOAT;
  else if (Match(TokenType::VARCHAR_TYPE)) {
    col.type = TypeId::VARCHAR;
    Expect(TokenType::LPAREN, "'(' after VARCHAR");
    const Token& n = Expect(TokenType::INTEGER, "VARCHAR length");
    try {
      unsigned long parsed = std::stoul(n.value);
      if (parsed == 0 || parsed > std::numeric_limits<uint32_t>::max())
        Error("VARCHAR length out of range");
      col.max_len = static_cast<uint32_t>(parsed);
    } catch (const std::exception&) {
      Error("invalid VARCHAR length");
    }
    Expect(TokenType::RPAREN, "')' after VARCHAR length");
  } else
    Error("expected INT, FLOAT, or VARCHAR type");
  return col;
}
std::unique_ptr<ASTNode> Parser::ParseCreate() {
  Expect(TokenType::CREATE, "CREATE");
  if (Match(TokenType::UNIQUE)) {
    Expect(TokenType::INDEX, "INDEX");
    return ParseCreateIndex(true);
  }
  if (Match(TokenType::INDEX)) {
    return ParseCreateIndex(false);
  }
  Expect(TokenType::TABLE, "TABLE");
  auto stmt = std::make_unique<CreateTableStmt>();
  stmt->table = Expect(TokenType::IDENTIFIER, "table name").value;
  Expect(TokenType::LPAREN, "'('");
  stmt->columns.push_back(ParseColumnDef());
  while (Match(TokenType::COMMA)) stmt->columns.push_back(ParseColumnDef());
  Expect(TokenType::RPAREN, "')'");
  return stmt;
}

std::unique_ptr<ASTNode> Parser::ParseCreateIndex(bool unique) {
  auto stmt = std::make_unique<CreateIndexStmt>();
  stmt->unique = unique;
  stmt->index_name = Expect(TokenType::IDENTIFIER, "index name").value;
  Expect(TokenType::ON, "ON");
  stmt->table = Expect(TokenType::IDENTIFIER, "table name").value;
  Expect(TokenType::LPAREN, "'('");
  stmt->column = Expect(TokenType::IDENTIFIER, "indexed column").value;
  Expect(TokenType::RPAREN, "')'");
  return stmt;
}

std::unique_ptr<ASTNode> Parser::ParseDelete() {
  Expect(TokenType::DELETE, "DELETE");
  Expect(TokenType::FROM, "FROM");
  auto stmt = std::make_unique<DeleteStmt>();
  stmt->table = Expect(TokenType::IDENTIFIER, "table name").value;
  if (Match(TokenType::WHERE)) stmt->where_clause = ParseExpression();
  return stmt;
}
std::unique_ptr<ASTNode> Parser::ParseUpdate() {
  Expect(TokenType::UPDATE, "UPDATE");
  auto stmt = std::make_unique<UpdateStmt>();
  stmt->table = Expect(TokenType::IDENTIFIER, "table name").value;
  Expect(TokenType::SET, "SET");
  do {
    std::string name = Expect(TokenType::IDENTIFIER, "column name").value;
    Expect(TokenType::EQ, "'='");
    stmt->assignments.emplace_back(std::move(name), ParseExpression());
  } while (Match(TokenType::COMMA));
  if (Match(TokenType::WHERE)) stmt->where_clause = ParseExpression();
  return stmt;
}

int Parser::BinaryPrecedence(TokenType t) {
  switch (t) {
    case TokenType::OR:
      return 1;
    case TokenType::AND:
      return 2;
    case TokenType::EQ:
    case TokenType::NEQ:
    case TokenType::LT:
    case TokenType::GT:
    case TokenType::LEQ:
    case TokenType::GEQ:
      return 3;
    case TokenType::PLUS:
    case TokenType::MINUS:
      return 4;
    case TokenType::STAR:
    case TokenType::SLASH:
      return 5;
    default:
      return -1;
  }
}
std::string Parser::TokenOpText(TokenType t) {
  switch (t) {
    case TokenType::OR:
      return "OR";
    case TokenType::AND:
      return "AND";
    case TokenType::EQ:
      return "=";
    case TokenType::NEQ:
      return "!=";
    case TokenType::LT:
      return "<";
    case TokenType::GT:
      return ">";
    case TokenType::LEQ:
      return "<=";
    case TokenType::GEQ:
      return ">=";
    case TokenType::PLUS:
      return "+";
    case TokenType::MINUS:
      return "-";
    case TokenType::STAR:
      return "*";
    case TokenType::SLASH:
      return "/";
    default:
      return "?";
  }
}
std::unique_ptr<Expr> Parser::ParseExpression(int min_prec) {
  auto lhs = ParseUnary();
  while (true) {
    TokenType op = Peek().type;
    int prec = BinaryPrecedence(op);
    if (prec < min_prec) break;
    Advance();
    auto rhs = ParseExpression(prec + 1);
    lhs = std::make_unique<BinaryExpr>(TokenOpText(op), std::move(lhs),
                                       std::move(rhs));
  }
  return lhs;
}
std::unique_ptr<Expr> Parser::ParseUnary() {
  if (Match(TokenType::NOT))
    return std::make_unique<UnaryExpr>("NOT", ParseUnary());
  if (Match(TokenType::MINUS))
    return std::make_unique<UnaryExpr>("-", ParseUnary());
  if (Match(TokenType::PLUS))
    return std::make_unique<UnaryExpr>("+", ParseUnary());
  return ParsePrimary();
}
std::unique_ptr<Expr> Parser::ParsePrimary() {
  if (Match(TokenType::LPAREN)) {
    auto expr = ParseExpression();
    Expect(TokenType::RPAREN, "')'");
    return expr;
  }
  if (Check(TokenType::INTEGER)) {
    Token t = Advance();
    try {
      const long long value = std::stoll(t.value);
      if (value < INT32_MIN || value > INT32_MAX) {
        Error("integer literal out of range");
      }
      return std::make_unique<IntLiteral>(static_cast<int32_t>(value));
    } catch (const std::exception&) {
      Error("invalid integer literal");
    }
  }
  if (Check(TokenType::FLOAT_LIT)) {
    Token token = Advance();
    return std::make_unique<FloatLiteral>(std::stof(token.value));
  }
  if (Check(TokenType::STRING)) {
    return std::make_unique<StrLiteral>(Advance().value);
  }
  if (Check(TokenType::IDENTIFIER)) {
    return std::make_unique<ColumnRef>(Advance().value);
  }
  Error("expected expression");
}
