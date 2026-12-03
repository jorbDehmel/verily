/**
 * @brief Abstract syntax trees, tokens, and token streams. This
 * is MIT-licensed copyware. No attribution or citation needed.
 * Jordan Dehmel, 2026.
 */

#pragma once

#include <cassert>
#include <compare>
#include <cstdint>
#include <filesystem>
#include <list>
#include <optional>
#include <set>
#include <string>
#include <sys/types.h>
#include <vector>

static_assert(__cplusplus >= 2020'00ULL,
              "C++ 2020 or later required");

/// A token with metadata about its type and location
struct Token {
  /// The text at this file location
  std::string text = "";

  /// The file this token came from
  std::filesystem::path file = "N/A";

  /// The line within the file
  uintmax_t line = 0;

  /// The column within the line within the file
  uintmax_t col = 0;

  /// Construct a token
  Token(const std::string &_t, const std::filesystem::path &_f,
        const uintmax_t &_l, const uintmax_t &_c)
      : text(_t), file(_f), line(_l), col(_c) {
  }

  /// Construct a token
  Token(const Token &_tok, const std::string &_t)
      : text(_t), file(_tok.file), line(_tok.line),
        col(_tok.col) {
  }

  /// True iff the texts are the same (does NOT need to be at
  /// the same location)
  inline bool operator==(const Token &_other) const noexcept {
    return text == _other.text;
  }

  /// For hashing
  inline std::strong_ordering
  operator<=>(const Token &_other) const noexcept {
    return text <=> _other.text;
  }
};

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
  inline bool done() const noexcept {
    return pos >= data.size();
  }

  /// Get the current token
  inline Token cur() const noexcept {
    if (pos >= data.size()) {
      return Token("EOF", "NULL", 0, 0);
    }
    return data.at(pos);
  }

  /// Append some text to parse after everything else
  inline void
  append(const std::vector<Token> &_to_append) noexcept {
    for (const auto &tok : _to_append) {
      data.push_back(tok);
    }
  }

  /// Prepend some text to parse next
  inline void
  prepend(const std::vector<Token> &_to_prepend) noexcept {
    std::vector<Token> new_data;
    new_data.assign(_to_prepend.begin(), _to_prepend.end());
    for (size_t i = pos; i < data.size(); ++i) {
      new_data.push_back(data[i]);
    }
    pos = 0;
    data.assign(new_data.begin(), new_data.end());
  }

  /// Advance to the next token
  inline void next() {
    ++pos;
  }

  /// Get the current token, then advance to the next one
  inline Token cur_next() {
    const auto out = cur();
    next();
    return out;
  }

  /// Assert that the current token is in 'what' and advance.
  /// Returns which of the expected tokens was matched.
  Token expect(std::set<std::string> what);
};

/// A single node in an Abstract Syntax Tree (AST)
struct ASTNode {
  /// The text of this node
  Token text;

  /// The children of this node
  std::vector<ASTNode> children;

  /// Construct with some text and children
  ASTNode(const Token &_text = Token("", "NULL", 0, 0),
          const std::vector<ASTNode> &_children = {})
      : text(_text), children(_children) {
    if (text.file == "N/A") {
      for (const auto &child : children) {
        if (child.text.file != "N/A") {
          text.file = child.text.file;
          text.line = child.text.line;
          text.col = child.text.col;
          break;
        }
      }
    }
  }

  /// Text has higher precedence than number of children which
  /// has higher precedence than any child. The i-th child has
  /// precedence over the (i + 1)-th.
  /// This is NOT necessarily a reduction order!
  bool operator<(const ASTNode &_other) const noexcept {
    if (text.text < _other.text.text) {
      return true;
    } else if (children.size() < _other.children.size()) {
      return true;
    } else if (children.size() > _other.children.size()) {
      return false;
    }
    for (size_t i = 0; i < children.size(); ++i) {
      if (children.at(i) < _other.children.at(i)) {
        return true;
      }
    }
    return false;
  }

  /// True iff the text is equivalent and all the children are
  bool operator==(const ASTNode &_other) const noexcept;

  /// True iff the root text is _other
  inline bool
  operator==(const std::string &_other) const noexcept {
    return text.text == _other;
  }

  /// True iff this node matches the other or any of its
  /// children do
  bool contains(const ASTNode &_what) const noexcept;

  /// True iff this node's text matches or recurse on children
  bool contains(const std::string &_what) const noexcept;

  /// Returns a COPY of this node, but with any instances
  /// equivalent to _to_replace replaced with _replace_with.
  ASTNode replace(const ASTNode &_to_replace,
                  const ASTNode &_replace_with) const noexcept;

  /// Many replacements (in precedent order). Returns a copy.
  ASTNode replace(const std::list<std::pair<ASTNode, ASTNode>>
                      &_replacements) const noexcept;

  /// Get the subterm at the given position
  std::optional<ASTNode>
  get(const std::list<size_t> &_pos) const noexcept;

  /// Return a copy with the value at the given position
  /// replaced by the given value
  ASTNode set(const std::list<size_t> &_pos,
              const ASTNode &) const;

  /// Passthrough to children.empty
  inline bool empty() const noexcept {
    return children.empty();
  }

  /// Passthrough to children.size
  inline size_t size() const noexcept {
    return children.size();
  }

  /// Passthrough to children.at
  inline ASTNode at(const size_t &_i) const {
    return children.at(_i);
  }

  /// Returns true iff _to_examine is of the form _form with
  /// free variables _free_variables (whose substitutions are
  /// logged in _substitutions).
  bool is_of_form(const ASTNode &_form,
                  std::set<ASTNode> &_free_variables,
                  std::list<std::pair<ASTNode, ASTNode>>
                      &_substitutions) const;
};

/// Prints an AST node as an S-expression
std::ostream &operator<<(std::ostream &_strm,
                         const ASTNode &_node);

/// If all the requirements are met, the consequences are
/// implied
struct InferenceRule {
  InferenceRule() {
  }

  InferenceRule(const std::set<ASTNode> &_fvs,
                const std::vector<ASTNode> &_reqs,
                const ASTNode &_cons,
                const std::optional<ASTNode> &_proof = {})
      : free_variables(_fvs), requirements(_reqs),
        consequence(_cons), proof(_proof) {
  }

  inline bool
  operator==(const InferenceRule &_other) const noexcept {
    return consequence == _other.consequence &&
           free_variables == _other.free_variables &&
           requirements == _other.requirements;
  }

  /// The free variables over both the requirements and
  /// the consequence
  std::set<ASTNode> free_variables;

  /// The things which must be known theorems
  std::vector<ASTNode> requirements;

  /// Given the requirements over some substitutions, derive
  /// this theorem
  ASTNode consequence;

  /// Either None if this is an axiom, or the AST which is the
  /// theorem form of this rule.
  std::optional<ASTNode> proof;

  /// Throws on failure
  ASTNode apply(const std::vector<ASTNode> &_premises) const;

  std::optional<ASTNode>
  try_apply(const std::vector<ASTNode> &_premises,
            std::list<std::pair<ASTNode, ASTNode>> &_subs)
      const noexcept;

  /// Silently returns none upon failure
  inline std::optional<ASTNode> try_apply(
      const std::vector<ASTNode> &_premises) const noexcept {
    std::list<std::pair<ASTNode, ASTNode>> subs;
    return try_apply(_premises, subs);
  }

  /// This applies ONCE to the largest subexpression and
  /// returns the result.
  ASTNode rewrite(const ASTNode &_upon,
                  bool &_did_something) const;

  /// Replace all instances of the given key with the given
  /// value
  InferenceRule replace(const ASTNode &_key,
                        const ASTNode &_value) const noexcept;

  /// `replace`, but for a bunch of pairs in a row
  inline InferenceRule
  replace(const std::list<std::pair<ASTNode, ASTNode>> &_subs)
      const noexcept {
    InferenceRule out = *this;
    for (const auto &p : _subs) {
      out = out.replace(p.first, p.second);
    }
    return out;
  }

  /// A more general version of apply which operates on one
  /// argument at a time. Throws on match failure or if
  /// _position is out of range.
  std::optional<InferenceRule>
  partial_apply(const size_t &_position,
                const ASTNode &_value) const noexcept;

  /// Partial apply, but for generics instead of arguments.
  InferenceRule
  partial_instantiate(const ASTNode &_generic_to_replace,
                      const ASTNode &_value) const;

  /// Repeated partial_apply
  inline std::optional<InferenceRule> partial_apply(
      const std::list<std::pair<size_t, ASTNode>> &_args)
      const noexcept {
    std::list<size_t> removed_positions;
    InferenceRule out = *this;
    for (const auto &p : _args) {
      size_t pos = p.first;
      for (const auto &removed_pos : removed_positions) {
        if (pos == removed_pos) {
          return {};
        } else if (pos > removed_pos) {
          --pos;
        }
      }
      removed_positions.push_back(p.first);

      const auto res = out.partial_apply(pos, p.second);
      if (res.has_value()) {
        out = res.value();
      } else {
        return {};
      }
    }
    return out;
  }

  /// Repeated partial instantiation
  inline InferenceRule partial_instantiate(
      const std::list<std::pair<ASTNode, ASTNode>> &_kv_pairs)
      const {
    InferenceRule out = *this;
    for (const auto &p : _kv_pairs) {
      out = out.partial_instantiate(p.first, p.second);
    }
    return out;
  }

  /// Create an ASTNode such that
  /// from_ASTNode(this->to_ASTNode()) == *this
  inline ASTNode
  to_ASTNode(const std::filesystem::path &_file,
             const uintmax_t &_line,
             const uintmax_t &_col) const noexcept {
    ASTNode over_block(Token("OVER", _file, _line, _col));
    for (const auto &fv : free_variables) {
      over_block.children.push_back(fv);
    }
    return ASTNode(
        Token("INFERENCE_RULE", _file, _line, _col),
        {
            over_block,
            ASTNode(Token("GIVEN", _file, _line, _col),
                    requirements),
            ASTNode(Token("DEDUCE", _file, _line, _col),
                    {consequence}),
            ASTNode(Token("PROOF", _file, _line, _col),
                    {proof.has_value()
                         ? proof.value()
                         : ASTNode(Token("NULL", _file, _line,
                                         _col))}),
        });
  }

  /// Helper
  inline ASTNode to_ASTNode(const Token &_pos) const noexcept {
    return to_ASTNode(_pos.file, _pos.line, _pos.col);
  }

  /// Decode an ASTNode such that
  /// from_ASTNode(this->to_ASTNode()) == *this
  inline static InferenceRule
  from_ASTNode(const ASTNode &_from) {
    assert(_from.size() == 4);
    const auto over_block = _from.at(0);
    const auto given_block = _from.at(1);
    const auto deduce_block = _from.at(2);
    assert(_from.at(3).text.text == "PROOF");
    assert(_from.at(3).size() == 1);
    const auto proof = _from.at(3).at(0);
    assert(deduce_block.size() == 1);
    assert(over_block.text.text == "OVER");
    assert(given_block.text.text == "GIVEN");
    assert(deduce_block.text.text == "DEDUCE");
    std::set<ASTNode> fvs;
    for (const auto &fv : over_block.children) {
      fvs.insert(fv);
    }
    return InferenceRule(
        fvs, given_block.children,
        deduce_block.children.front(),
        proof == ASTNode(Token(_from.text, "NULL"))
            ? std::optional<ASTNode>()
            : proof);
  }

protected:
  /// Get a list of all places where a rewrite would work in _t
  std::list<std::list<size_t>> get_rewrite_locations(
      const ASTNode &_t,
      const std::list<size_t> &_cur_pos) const;
};

/// Print a rule
std::ostream &operator<<(std::ostream &, const InferenceRule &);
