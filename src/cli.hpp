#pragma once

#include "inference.hpp"
#include "packages.hpp"
#include "parse.hpp"
#include "trusted.hpp"
#include <filesystem>
#include <functional>
#include <iostream>

/// Location as a string
std::string locstr(const Location &_t);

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
    parser.ts.append(lex_text(_str, _cur_path));
  }

  /// Execute a statement
  void
  process_statement(const ASTNode &_stmt,
                    const std::filesystem::path &_cur_path);

  /// Do a file, executing each statement sequentially
  void do_file(const std::filesystem::path &_fp,
               const std::filesystem::path &_cur_path);

  /// List all rules and theorems
  void ls() const noexcept;

  /// Manages known information
  InferenceMaker im;

  /// The current goal
  ASTNode goal = ASTNode("NULL");

  /// Package manager
  PackageManager package_manager;

  /// If true, prints some extra info
  bool debug = false;

  /// The set of files to blacklist from visiting again
  std::set<std::filesystem::path> visited_files;

  /// Called by 'meta' / 'setting' / 'option' statements. This
  /// is for the CLI to handle.
  std::function<void(Verily &, const ASTNode &)> meta_handler =
      [](Verily &, const ASTNode &_c) -> void {
    std::cout << "Unhandled meta call: " << _c << "\n";
  };
};
