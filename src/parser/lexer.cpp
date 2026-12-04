#include "lexer.h"

#include <cctype>
#include <stdexcept>
#include <unordered_map>

namespace {
const std::unordered_map<std::string, TokenType>& KeywordTable() {
  static const std::unordered_map<std::string, TokenType> kKeywords = {
      {"SELECT", TokenType::SELECT},
      {"INSERT", TokenType::INSERT},
      {"INTO", TokenType::INTO},
      {"VALUES", TokenType::VALUES},
      {"FROM", TokenType::FROM},
      {"WHERE", TokenType::WHERE},
      {"CREATE", TokenType::CREATE},
      {"TABLE", TokenType::TABLE},
      {"DELETE", TokenType::DELETE},
      {"UPDATE", TokenType::UPDATE},
      {"SET", TokenType::SET},
      {"AND", TokenType::AND},
      {"OR", TokenType::OR},
      {"NOT", TokenType::NOT},
      {"INT", TokenType::INT_TYPE},
      {"VARCHAR", TokenType::VARCHAR_TYPE},
      {"FLOAT", TokenType::FLOAT_TYPE},
      {"INDEX", TokenType::INDEX},
      {"ON", TokenType::ON},
      {"UNIQUE", TokenType::UNIQUE},
  };
  return kKeywords;
}

std::string ToUpper(const std::string& s) {
  std::string out = s;
  for (char& c : out)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return out;
}
}  // namespace

const char* TokenTypeName(TokenType type) {
  switch (type) {
    case TokenType::SELECT:
      return "SELECT";
    case TokenType::INSERT:
      return "INSERT";
    case TokenType::INTO:
      return "INTO";
    case TokenType::VALUES:
      return "VALUES";
    case TokenType::FROM:
      return "FROM";
    case TokenType::WHERE:
      return "WHERE";
    case TokenType::CREATE:
      return "CREATE";
    case TokenType::TABLE:
      return "TABLE";
    case TokenType::DELETE:
      return "DELETE";
    case TokenType::UPDATE:
      return "UPDATE";
    case TokenType::SET:
      return "SET";
    case TokenType::AND:
      return "AND";
    case TokenType::OR:
      return "OR";
    case TokenType::NOT:
      return "NOT";
    case TokenType::INT_TYPE:
      return "INT_TYPE";
    case TokenType::VARCHAR_TYPE:
      return "VARCHAR_TYPE";
    case TokenType::FLOAT_TYPE:
      return "FLOAT_TYPE";
    case TokenType::INDEX:
      return "INDEX";
    case TokenType::ON:
      return "ON";
    case TokenType::UNIQUE:
      return "UNIQUE";
    case TokenType::INTEGER:
      return "INTEGER";
    case TokenType::STRING:
      return "STRING";
    case TokenType::FLOAT_LIT:
      return "FLOAT_LIT";
    case TokenType::IDENTIFIER:
      return "IDENTIFIER";
    case TokenType::EQ:
      return "EQ";
    case TokenType::NEQ:
      return "NEQ";
    case TokenType::LT:
      return "LT";
    case TokenType::GT:
      return "GT";
    case TokenType::LEQ:
      return "LEQ";
    case TokenType::GEQ:
      return "GEQ";
    case TokenType::PLUS:
      return "PLUS";
    case TokenType::MINUS:
      return "MINUS";
    case TokenType::STAR:
      return "STAR";
    case TokenType::SLASH:
      return "SLASH";
    case TokenType::LPAREN:
      return "LPAREN";
    case TokenType::RPAREN:
      return "RPAREN";
    case TokenType::COMMA:
      return "COMMA";
    case TokenType::SEMICOLON:
      return "SEMICOLON";
    case TokenType::DOT:
      return "DOT";
    case TokenType::END_OF_INPUT:
      return "END_OF_INPUT";
    case TokenType::ERROR:
      return "ERROR";
  }
  return "UNKNOWN";
}

char Lexer::Peek(int offset) const {
  size_t p = pos_ + static_cast<size_t>(offset);
  if (p >= input_.size()) return '\0';
  return input_[p];
}
char Lexer::Advance() {
  char c = input_[pos_++];
  if (c == '\n') line_++;
  return c;
}

void Lexer::SkipWhitespace() {
  while (pos_ < input_.size()) {
    char c = Peek();
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      Advance();
      continue;
    }
    // Ignore SQL comments until the end of the line.
    if (c == '-' && Peek(1) == '-') {
      while (pos_ < input_.size() && Peek() != '\n') Advance();
      continue;
    }
    break;
  }
}

Token Lexer::ReadNumber() {
  size_t start = pos_;
  int start_line = line_;
  bool is_float = false;
  while (isdigit(static_cast<unsigned char>(Peek()))) Advance();
  if (Peek() == '.' && isdigit(static_cast<unsigned char>(Peek(1)))) {
    is_float = true;
    Advance();
    while (isdigit(static_cast<unsigned char>(Peek()))) Advance();
  }
  std::string text = input_.substr(start, pos_ - start);
  return {is_float ? TokenType::FLOAT_LIT : TokenType::INTEGER, text,
          start_line};
}

Token Lexer::ReadString() {
  const int start_line = line_;
  Advance();  // Skip the opening quote.
  std::string value;

  while (pos_ < input_.size()) {
    char c = Advance();
    if (c == '\'') {
      // SQL escapes a quote inside a string by doubling it: 'it''s'.
      if (Peek() == '\'') {
        Advance();
        value.push_back('\'');
        continue;
      }
      return {TokenType::STRING, value, start_line};
    }
    value.push_back(c);
  }
  return {TokenType::ERROR, "unterminated string literal", start_line};
}

Token Lexer::ReadIdentifierOrKeyword() {
  size_t start = pos_;
  int start_line = line_;
  while (isalnum(static_cast<unsigned char>(Peek())) || Peek() == '_')
    Advance();

  std::string text = input_.substr(start, pos_ - start);
  std::string upper = ToUpper(text);

  auto it = KeywordTable().find(upper);
  if (it != KeywordTable().end()) {
    return {it->second, upper, start_line};
  }
  return {TokenType::IDENTIFIER, text, start_line};
}
Token Lexer::NextToken() {
  SkipWhitespace();

  if (pos_ >= input_.size()) return {TokenType::END_OF_INPUT, "", line_};

  char c = Peek();

  if (isdigit(static_cast<unsigned char>(c))) return ReadNumber();
  if (c == '\'') return ReadString();
  if (isalpha(static_cast<unsigned char>(c)) || c == '_')
    return ReadIdentifierOrKeyword();

  int start_line = line_;
  Advance();

  switch (c) {
    case '=':
      return {TokenType::EQ, "=", start_line};
    case '<':
      if (Peek() == '=') {
        Advance();
        return {TokenType::LEQ, "<=", start_line};
      }
      return {TokenType::LT, "<", start_line};
    case '>':
      if (Peek() == '=') {
        Advance();
        return {TokenType::GEQ, ">=", start_line};
      }
      return {TokenType::GT, ">", start_line};
    case '!':
      if (Peek() == '=') {
        Advance();
        return {TokenType::NEQ, "!=", start_line};
      }
      return {TokenType::ERROR, "!", start_line};
    case '+':
      return {TokenType::PLUS, "+", start_line};
    case '-':
      return {TokenType::MINUS, "-", start_line};
    case '*':
      return {TokenType::STAR, "*", start_line};
    case '/':
      return {TokenType::SLASH, "/", start_line};
    case '(':
      return {TokenType::LPAREN, "(", start_line};
    case ')':
      return {TokenType::RPAREN, ")", start_line};
    case ',':
      return {TokenType::COMMA, ",", start_line};
    case ';':
      return {TokenType::SEMICOLON, ";", start_line};
    case '.':
      return {TokenType::DOT, ".", start_line};
    default:
      return {TokenType::ERROR, std::string(1, c), start_line};
  }
}
std::vector<Token> Lexer::Tokenize() {
  std::vector<Token> tokens;
  while (true) {
    Token t = NextToken();
    tokens.push_back(t);
    if (t.type == TokenType::END_OF_INPUT) break;
  }
  return tokens;
}