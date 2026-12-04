#pragma once
#include <string>
#include <vector>

#include "ast.h"
class Lexer {
 public:
  explicit Lexer(const std::string& input) : input_(input), pos_(0), line_(1) {}
  Token NextToken();
  std::vector<Token> Tokenize();

 private:
  std::string input_;
  size_t pos_;
  int line_;
  void SkipWhitespace();
  Token ReadNumber();
  Token ReadString();
  Token ReadIdentifierOrKeyword();
  char Peek(int offset = 0) const;
  char Advance();
};