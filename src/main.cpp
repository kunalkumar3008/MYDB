#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

#include "catalog/catalog.h"
#include "execution/executor.h"
#include "parser/lexer.h"
#include "parser/parser.h"
#include "storage/buffer_pool.h"
#include "storage/disk_manager.h"

namespace {

constexpr const char* kVersion = "0.1.0";
constexpr const char* kPrompt = "mydb> ";
constexpr const char* kContinuePrompt = "   -> ";

struct Settings {
  bool timer = false;
};

class TerminalMode {
 public:
  explicit TerminalMode(bool enabled) {
    if (enabled && tcgetattr(STDIN_FILENO, &original_) == 0) {
      termios raw = original_;
      raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
      raw.c_cc[VMIN] = 1;
      raw.c_cc[VTIME] = 0;
      active_ = tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == 0;
    }
  }
  ~TerminalMode() { Restore(); }
  void Restore() {
    if (active_) {
      tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_);
      active_ = false;
    }
  }

 private:
  bool active_ = false;
  termios original_{};
};

bool ReadLine(const std::string& prompt, std::string& line,
              std::vector<std::string>& history) {
  std::cout << prompt << std::flush;
  if (!isatty(STDIN_FILENO))
    return static_cast<bool>(std::getline(std::cin, line));

  TerminalMode terminal(true);
  std::size_t history_pos = history.size();
  std::string draft;
  line.clear();
  char ch = 0;
  while (std::cin.get(ch)) {
    if (ch == '\n' || ch == '\r') {
      std::cout << '\n';
      if (!line.empty() && (history.empty() || history.back() != line))
        history.push_back(line);
      terminal.Restore();
      return true;
    }
    if (ch == 4) {
      if (line.empty()) {
        std::cout << '\n';
        terminal.Restore();
        return false;
      }
      continue;
    }
    if (ch == 3) {
      line.clear();
      std::cout << "^C\n";
      terminal.Restore();
      return true;
    }
    if (ch == 27) {
      char a = 0, b = 0;
      if (!std::cin.get(a) || !std::cin.get(b) || a != '[') continue;
      if (b == 'A' && !history.empty() && history_pos > 0) {
        if (history_pos == history.size()) draft = line;
        line = history[--history_pos];
      } else if (b == 'B') {
        if (history_pos < history.size()) ++history_pos;
        line = history_pos == history.size() ? draft : history[history_pos];
      } else {
        continue;
      }
      std::cout << '\r' << "\033[2K" << prompt << line << std::flush;
      continue;
    }
    if (ch == 127 || ch == 8) {
      if (!line.empty()) {
        line.pop_back();
        std::cout << "\b \b" << std::flush;
      }
      continue;
    }
    if (ch >= 32) {
      line.push_back(ch);
      std::cout << ch << std::flush;
    }
  }
  terminal.Restore();
  return false;
}

std::string ToString(const Value& value) {
  return std::visit(
      [](const auto& item) {
        std::ostringstream out;
        out << item;
        return out.str();
      },
      value);
}

bool IsNumeric(const Value& value) {
  return std::visit(
      [](const auto& item) {
        return std::is_arithmetic_v<std::decay_t<decltype(item)>>;
      },
      value);
}

void PrintCell(const std::string& text, std::size_t width, bool right,
               bool last) {
  if (right) {
    std::cout << std::right << std::setw(static_cast<int>(width)) << text;
  } else if (last) {
    std::cout << text;
  } else {
    std::cout << std::left << std::setw(static_cast<int>(width)) << text;
  }
}

void PrintRow(const std::vector<std::string>& cells,
              const std::vector<std::size_t>& widths,
              const std::vector<bool>& right_aligned) {
  for (std::size_t i = 0; i < widths.size(); ++i) {
    std::cout << (i == 0 ? " " : " | ");
    const std::string& text = i < cells.size() ? cells[i] : std::string();
    PrintCell(text, widths[i], right_aligned[i], i + 1 == widths.size());
  }
  std::cout << '\n';
}

void PrintResult(const QueryResult& result) {
  if (!result.success) {
    std::cout.flush();
    std::cerr << "Error: " << result.message << '\n';
    return;
  }

  if (result.columns.empty()) {
    std::cout << (result.message.empty() ? "OK" : result.message) << '\n';
    return;
  }

  const std::size_t ncols = result.columns.size();

  std::vector<std::vector<std::string>> cells;
  cells.reserve(result.rows.size());
  for (const auto& row : result.rows) {
    std::vector<std::string> values;
    values.reserve(row.size());
    for (const auto& value : row) values.push_back(ToString(value));
    cells.push_back(std::move(values));
  }

  std::vector<bool> right_aligned(ncols, !result.rows.empty());
  for (const auto& row : result.rows)
    for (std::size_t i = 0; i < ncols; ++i)
      if (i >= row.size() || !IsNumeric(row[i])) right_aligned[i] = false;

  std::vector<std::size_t> widths(ncols);
  for (std::size_t i = 0; i < ncols; ++i) widths[i] = result.columns[i].size();
  for (const auto& row : cells)
    for (std::size_t i = 0; i < row.size() && i < ncols; ++i)
      widths[i] = std::max(widths[i], row[i].size());

  PrintRow(result.columns, widths, right_aligned);

  for (std::size_t i = 0; i < ncols; ++i) {
    if (i) std::cout << '+';
    std::cout << std::string(widths[i] + 2, '-');
  }
  std::cout << '\n';

  for (const auto& row : cells) PrintRow(row, widths, right_aligned);

  std::cout << '(' << cells.size() << (cells.size() == 1 ? " row)" : " rows)")
            << "\n\n";
}

void PrintBanner(const std::string& db_file) {
  std::cout << "MyDB version " << kVersion << '\n'
            << "Connected to database \"" << db_file << "\".\n"
            << "Enter \".help\" for usage hints.\n\n";
}

void PrintHelp() {
  std::cout << "  .help              Show this message\n"
            << "  .timer on|off      Turn the execution timer on or off\n"
            << "  .quit              Exit this program\n"
            << "  .exit              Exit this program\n"
            << '\n'
            << "SQL statements must be terminated with a semicolon (;).\n"
            << "Statements may span multiple lines.\n\n";
}

bool HandleDotCommand(const std::string& line, Settings& settings) {
  std::istringstream in(line);
  std::string command, arg;
  in >> command >> arg;

  if (command == ".quit" || command == ".exit") return true;
  if (command == ".help") {
    PrintHelp();
    return false;
  }
  if (command == ".timer") {
    if (arg == "on" || arg == "1")
      settings.timer = true;
    else if (arg == "off" || arg == "0")
      settings.timer = false;
    else
      std::cerr << "Usage: .timer on|off\n";
    return false;
  }
  std::cerr << "Error: unknown command: \"" << command
            << "\". Enter \".help\" for help.\n";
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  const std::string db_file = argc > 1 ? argv[1] : "mydb.data";
  try {
    DiskManager disk(db_file);
    BufferPoolManager buffer_pool(64, &disk);
    Catalog catalog(&buffer_pool);
    Executor executor(&catalog);

    PrintBanner(db_file);
    Settings settings;
    std::string line;
    std::string statement;
    std::vector<std::string> history;

    while (true) {
      if (!ReadLine(statement.empty() ? kPrompt : kContinuePrompt, line,
                    history))
        break;

      if (statement.empty()) {
        if (line.empty()) continue;
        if (line[0] == '.') {
          if (HandleDotCommand(line, settings)) break;
          continue;
        }
      }

      statement += line + '\n';
      if (line.find(';') == std::string::npos) continue;

      const auto start = std::chrono::steady_clock::now();
      try {
        Lexer lexer(statement);
        Parser parser(lexer.Tokenize());
        const auto ast = parser.Parse();
        PrintResult(executor.Execute(*ast));
      } catch (const std::exception& error) {
        std::cout.flush();
        std::cerr << "Error: " << error.what() << "\n\n";
      }

      if (settings.timer) {
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - start)
                              .count();
        std::cout << "Time: " << std::fixed << std::setprecision(3) << ms
                  << " ms\n\n";
      }
      statement.clear();
    }

    if (!statement.empty())
      std::cerr << "Error: input ended before the statement was terminated "
                   "with ';'.\n";
  } catch (const std::exception& error) {
    std::cerr << "Fatal error: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
