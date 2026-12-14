/// Lexes and parses verily.

#pragma once

#include "trusted.hpp"
#include <filesystem>

/// A sequence of tokens used in parsing
class TokenStream {
public:
  /// The tokens
  std::vector<Token> data;

  /// The current index into data
  uintmax_t pos;

  /// Implicit constructor
  TokenStream() : data({}), pos(0) {
  }

  /// Initialize to the beginning of the token list
  TokenStream(const std::vector<Token> &_tokens)
      : data(_tokens), pos(0) {
  }

  /// True iff we have advanced passed the end of the stream
  bool done() const noexcept;

  /// Get the current token
  Token cur() const noexcept;

  /// Append some text to parse after everything else
  void append(const std::vector<Token> &_to_append) noexcept;

  /// Prepend some text to parse next
  void prepend(const std::vector<Token> &_to_prepend) noexcept;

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

  /// Parses a global scope
  ASTNode parse();

  /// Parses a single statement
  ASTNode parse_statement();

  /// Parses an expression in colinear time WRT number of
  /// operations, number of tokens in expression. This is a
  /// little baby push-reduce + linear recursive descent
  /// parser all of its own.
  ASTNode parse_expr();

  /// Parse a proof, EG after 'by' in a theorem statement
  ASTNode parse_proof();

  /// Parse an expression from a list
  ASTNode
  parse_expr_from_list(const std::list<ASTNode> &input_items);

  /// The order of operations (if you can believe it)
  std::list<std::pair<std::string, InferenceRule>>
      order_of_operations;

  /// Tokens which indicate that an expression is done
  std::set<std::string> expression_terminators = {
      ",", ";", "over", "given", "deduce", "before",
      "{", "}", "by",   "wts",   "as",     "on"};
};
