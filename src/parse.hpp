/// Lexes and parses verily.

#pragma once

#include "trusted.hpp"
#include <filesystem>
#include <stdexcept>

/// Metadata about where a token came from
struct Location {
  /// Construct
  Location(const std::string &_f, const size_t &_l,
           const size_t &_c)
      : file(_f), line(_l), col(_c) {
  }

  /// For comparison
  bool operator==(const Location &_other) const noexcept;

  /// For STL
  std::strong_ordering
  operator<=>(const Location &_other) const noexcept;

  /// The file this token came from
  std::filesystem::path file = "N/A";

  /// The line within the file
  size_t line = 0;

  /// The column within the line within the file
  size_t col = 0;
};

/// A sequence of tokens used in parsing
class TokenStream {
public:
  /// The tokens
  std::vector<Token> data;

  /// Their locations
  std::vector<Location> locs;

  /// The current index into data
  uintmax_t pos;

  /// Initialize to the beginning of the token list
  TokenStream(const std::vector<Token> &_tokens = {},
              const std::vector<Location> &_locs = {})
      : data(_tokens), locs(_locs), pos(0) {
    if (_tokens.size() != _locs.size()) {
      throw std::runtime_error("Incorrect number of locations");
    }
  }

  /// True iff we have advanced passed the end of the stream
  bool done() const noexcept;

  /// Get the current token
  Token cur() const noexcept;

  /// Get the current location
  Location loc() const;

  /// Append some text to parse after everything else
  void append(const TokenStream &_other) noexcept;

  /// Prepend some text to parse next
  void prepend(const TokenStream &_other) noexcept;

  /// Advance to the next token
  void next();

  /// Get the current token, then advance to the next one
  Token cur_next();

  /// Assert that the current token is in 'what' and advance.
  /// Returns which of the expected tokens was matched.
  Token expect(std::set<std::string> what);
};

/// Load the contents of a file to a string
std::string load_file(const std::filesystem::path &_fp);

/// Given some text from some file, lex it
TokenStream lex_text(const std::string &_text,
                     const std::filesystem::path &_fp);

/// Load and lex a file's contents
TokenStream lex_file(const std::filesystem::path &_fp);

/// An object which takes a token stream and produces an AST
class Parser {
public:
  /// If true, prints some extra info
  bool debug = false;

  /// The token stream we are looking at
  TokenStream ts;

  /// Implicit constructor
  Parser() {
  }

  /// Construct from a given token stream
  Parser(const TokenStream &_ts) : ts(_ts) {
  }

  /// Get the current location
  Location loc() const noexcept;

  /// Parses a single statement
  ASTNode parse_statement();

  /// The order of operations (if you can believe it)
  std::list<std::pair<std::string, InferenceRule>>
      order_of_operations;

protected:
  /// Parses an expression in colinear time WRT number of
  /// operations, number of tokens in expression. This is a
  /// little baby push-reduce + linear recursive descent
  /// parser all of its own.
  ASTNode parse_expr();

  /// Parse an expression from a list
  ASTNode
  parse_expr_from_list(const std::list<ASTNode> &input_items);

  /// Tokens which indicate that an expression is done
  std::set<std::string> expression_terminators = {
      ",", ";", "over", "given", "deduce", "before",
      "{", "}", "by",   "wts",   "as",     "on"};
};
