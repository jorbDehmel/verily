#pragma once

#include "packages.hpp"
#include "parse.hpp"
#include "trusted.hpp"
#include <filesystem>
#include <functional>
#include <iostream>
#include <vector>

/// Processes ASTNode commands and provides other creature
/// comforts.
class Verily {
public:
  Verily(const bool &_debug = false) : debug(_debug) {
    parser.debug = _debug;
  }

  /// Invoked when parse_and_process is called
  Parser parser;

  /// We will parse the given string after exhausting all
  /// existing data.
  inline void
  append_parse(const std::string &_str,
               const std::filesystem::path &_cur_path) {
    const auto tokens = lex_text(_str, _cur_path).data;
    parser.ts.append(tokens);
  }

  /// Parse and process a statement
  inline ASTNode
  parse_and_process(const std::filesystem::path &_cur_path) {
    const auto stmt = parser.parse_statement();
    if (debug) {
      std::cout << "Parsed " << stmt << ", now processing.\n";
    }
    process_statement(stmt, _cur_path);
    return stmt;
  }

  /// Prints the rules, axioms, and selected theorems in JSON
  /// encoding
  void json(std::ostream &_strm) const;

  /// Execute a statement
  void
  process_statement(const ASTNode &_stmt,
                    const std::filesystem::path &_cur_path);

  /// Do a file, executing each statement sequentially
  void do_file(const std::filesystem::path &_fp);

  /// List all rules and theorems
  void ls() const noexcept;

  /// Turns a 'by' block into an actual theorem
  std::optional<InferenceMaker::Theorem>
  process_proof(const ASTNode &_goal, const ASTNode &_proof,
                const Token &_name);

  /// Throws an error if the given theorem is bunk
  void check_proof(const InferenceMaker::Theorem &_thm);

  /// Manages known information
  InferenceMaker im;

  /// Package manager
  PackageManager package_manager;

  /// If true, prints some extra info
  bool debug = false;

  /// If true, uses secondary proof checking
  bool check = false;

  /// The set of files to blacklist from visiting again
  std::set<std::filesystem::path> visited_files;

  /// Called by 'meta' / 'setting' / 'option' statements. This
  /// is for the CLI to handle.
  std::function<void(Verily &, const ASTNode &)> meta_handler =
      [](Verily &, const ASTNode &_c) -> void {
    std::cout << "Unhandled meta call: " << _c << "\n";
  };
};
