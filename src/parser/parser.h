#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "ast.h"

class ParseError : public std::runtime_error {
 public:
  explicit ParseError(const std::string& msg) : std::runtime_error(msg) {}
};

class Parser {
 public:
  explicit Parser(std::vector<Token> tokens);
  std::unique_ptr<ASTNode> Parse();

 private:
  std::vector<Token> tokens_;
  size_t pos_;

  const Token& Peek(int offset = 0) const;
  const Token& Advance();
  bool Check(TokenType t) const;
  bool Match(TokenType t);
  const Token& Expect(TokenType t, const std::string& what);

  [[noreturn]] void Error(const std::string& msg) const;

  std::unique_ptr<ASTNode> ParseStatement();
  std::unique_ptr<ASTNode> ParseSelect();
  std::unique_ptr<ASTNode> ParseInsert();
  std::unique_ptr<ASTNode> ParseCreate();
  std::unique_ptr<ASTNode> ParseCreateIndex(bool unique);
  std::unique_ptr<ASTNode> ParseDelete();
  std::unique_ptr<ASTNode> ParseUpdate();

  std::unique_ptr<Expr> ParseExpression(int min_prec = 0);
  std::unique_ptr<Expr> ParseUnary();
  std::unique_ptr<Expr> ParsePrimary();

  static int BinaryPrecedence(TokenType t);
  static std::string TokenOpText(TokenType t);

  Column ParseColumnDef();
};