
#pragma once

#include <cassert>
#include <compare>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <sys/types.h>
#include <variant>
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
  bool operator==(const Token &_other) const noexcept;

  /// For hashing
  std::strong_ordering
  operator<=>(const Token &_other) const noexcept;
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

/// A single node in an Abstract Syntax Tree (AST)
struct ASTNode {
  /// The text of this node
  Token text;

  /// The children of this node
  std::vector<ASTNode> children;

  /// Construct with some text and children
  ASTNode(const Token &_text = Token("", "NULL", 0, 0),
          const std::vector<ASTNode> &_children = {});

  /// Text has higher precedence than number of children which
  /// has higher precedence than any child. The i-th child has
  /// precedence over the (i + 1)-th.
  /// This is NOT necessarily a reduction order!
  bool operator<(const ASTNode &_other) const noexcept;

  /// True iff the text is equivalent and all the children are
  bool operator==(const ASTNode &_other) const noexcept;

  /// True iff the root text is _other
  bool operator==(const std::string &_other) const noexcept;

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
  bool empty() const noexcept;

  /// Passthrough to children.size
  size_t size() const noexcept;

  /// Passthrough to children.at
  ASTNode at(const size_t &_i) const;

  /// Returns true iff _to_examine is of the form _form with
  /// free variables _free_variables (whose substitutions are
  /// logged in _substitutions).
  bool is_of_form(const ASTNode &_form,
                  std::set<ASTNode> &_free_variables,
                  std::list<std::pair<ASTNode, ASTNode>>
                      &_substitutions) const;
};

using Subs = std::list<std::pair<ASTNode, ASTNode>>;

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
                const ASTNode &_cons)
      : free_variables(_fvs), requirements(_reqs),
        consequence(_cons) {
  }

  /// Independent of proof
  bool operator==(const InferenceRule &_other) const noexcept =
      default;

  /// The free variables over both the requirements and
  /// the consequence
  std::set<ASTNode> free_variables;

  /// The things which must be known theorems
  std::vector<ASTNode> requirements;

  /// Given the requirements over some substitutions, derive
  /// this theorem
  ASTNode consequence;

  /// Throws on failure
  ASTNode apply(const std::vector<ASTNode> &_premises) const;

  std::optional<ASTNode>
  try_apply(const std::vector<ASTNode> &_premises,
            Subs &_subs) const noexcept;

  /// Silently returns none upon failure
  std::optional<ASTNode> try_apply(
      const std::vector<ASTNode> &_premises) const noexcept;

  /// This applies ONCE to the largest subexpression and
  /// returns the result.
  ASTNode rewrite(const ASTNode &_upon,
                  bool &_did_something) const;

  /// Replace all instances of the given key with the given
  /// value
  InferenceRule replace(const ASTNode &_key,
                        const ASTNode &_value) const noexcept;

  /// `replace`, but for a bunch of pairs in a row
  InferenceRule replace(const Subs &_subs) const noexcept;

  /// Repeated partial_apply
  std::optional<InferenceRule> partial_apply(
      const std::list<std::pair<size_t, ASTNode>> &_args)
      const noexcept;

  /// Repeated partial instantiation
  InferenceRule
  partial_instantiate(const Subs &_kv_pairs) const;

  /// Create an ASTNode such that
  /// from_ASTNode(this->to_ASTNode()) == *this
  ASTNode to_ASTNode(const std::filesystem::path &_file,
                     const uintmax_t &_line,
                     const uintmax_t &_col) const noexcept;

  /// Helper
  ASTNode to_ASTNode(const Token &_pos) const noexcept;

  /// Decode an ASTNode such that
  /// from_ASTNode(this->to_ASTNode()) == *this
  static InferenceRule from_ASTNode(const ASTNode &_from);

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

protected:
  /// Get a list of all places where a rewrite would work in _t
  std::list<std::list<size_t>> get_rewrite_locations(
      const ASTNode &_t,
      const std::list<size_t> &_cur_pos) const;
};

/// Print a rule
std::ostream &operator<<(std::ostream &, const InferenceRule &);

/// {} is assumption, otherwise must be a rule application
using Proof =
    std::variant<struct ApplicationStep,
                 struct InstantiationStep, struct RewriteStep,
                 struct Assumption>;

///
struct ApplicationStep {
  /// The rule beforehand
  InferenceRule r;

  /// Proof of the rule
  std::shared_ptr<Proof> r_pf;

  /// Which antecedent it targets
  size_t arg_index;

  /// What the rule was applied to
  ASTNode arg;

  /// Proof of the arg
  std::shared_ptr<Proof> arg_pf;
};

///
struct RewriteStep {
  /// The rule to be used
  InferenceRule r;

  /// Proof of the rule
  std::shared_ptr<Proof> r_pf;

  /// What the rule was applied to
  ASTNode arg;

  /// Proof of the arg
  std::shared_ptr<Proof> arg_pf;
};

///
struct InstantiationStep {
  /// The rule beforehand
  InferenceRule r;

  /// Proof of the rule
  std::shared_ptr<Proof> r_pf;

  /// Which free variable was replaced
  ASTNode fv;

  /// The thing the fv was replaced by
  ASTNode replacement;
};

///
struct Assumption {
  /// The thing assumed
  InferenceRule value;
};

/// A maker of inferences. It takes rules and axioms and deduces
/// theorems
class InferenceMaker {
public:
  /// A fact (with proof)
  struct Theorem {
    /// The thing that is known
    InferenceRule thm;

    /// How it is known
    std::shared_ptr<Proof> pf;
  };

  /// Keeps all the info
  struct Frame {
    /// Generics
    std::set<ASTNode> generics;

    /// Statements which are known to be true (and proofs)
    std::map<Token, Theorem> theorems;

    /// Statements currently being proven
    std::list<ASTNode> goals;

    /// A list of 3-tuples, each of which is (goal,
    /// pending_proof_of, fw_rule), where pending_proof_of is a
    /// list of later goals whose proof must be inserted.
    std::list<
        std::tuple<ASTNode, std::vector<ASTNode>, Theorem>>
        pending_goals;
  };

  /// Apply, but backwards.
  void backward_apply(const Token &_rule_name,
                      const Theorem &_rule,
                      const ASTNode &_goal);

  /// Adds an axiomatic (EG not generic, no antecedents) AST
  /// without proof
  void add_assumption(const Token &_name,
                      const ASTNode &_what) noexcept;

  /// Adds a rule without proof
  void add_assumption(const Token &_name,
                      const InferenceRule &_what) noexcept;

  /// Gets a theorem by name
  Theorem get_theorem_by_name(const std::string &_name) const;

  /// Gets a theorem by theorem
  std::optional<Theorem>
  get_theorem_by_value(const ASTNode &_thm) const noexcept;

  /// Get all facts from all existing frames. Returns a list of
  /// 2-tuples (name, theorem)
  std::list<std::pair<Token, Theorem>>
  get_all_facts() const noexcept;

  /// List everything
  void ls() const noexcept;

  /// Return _prefix + to_string(i), where i is the smallest
  /// integer where the result is unique
  std::string
  fresh_with_prefix(const std::string &_prefix) const noexcept;

  /// If _name is NULL, return a fresh name with the given
  /// prefix. Otherwise, just return _name.
  std::string
  fix_name(const std::string &_name,
           const std::string &_prefix) const noexcept;

  /// Push a frame
  void push(const std::set<ASTNode> &_generics = {}) noexcept;

  /// Pop the most recent frame (if there is one), adding its
  /// discoveries as rules WRT the current assumptions, FVs
  void pop();

  /// Pop the most recent frame WITHOUT adding any of its
  /// discoveries as rules
  void abort_frame();

  /// Add a goal
  void open_goal(const ASTNode &_goal);

  /// Get the goals of the current frame only
  std::list<ASTNode> get_current_goals() const;

  ///
  void name_theorem(const ASTNode &_thm, const Token &_name);

  ///
  void duplicate_theorem(const Token &_existing_name,
                         const Token &_new_name);

  ///
  void rewrite(const Token &_rule_name, const Token &_target,
               const Token &_as);

  ///
  void partially_instantiate(const Token &_rule_name,
                             const ASTNode &_fv_to_replace,
                             const ASTNode &_replace_with,
                             const Token &_as);

  ///
  void partially_apply(const Token &_rule_name,
                       const size_t &_arg_index,
                       const Token &_arg_name,
                       const Token &_as);

  /// If true, prints some extra info
  bool debug = false;

private:
  /// Adds a theorem
  const Theorem add_theorem(const Token &_name,
                            const Theorem &_thm);

  /// Where all the data is stored
  std::list<Frame> frames = {Frame()};
};

/// Print a theorem
std::ostream &operator<<(std::ostream &,
                         const InferenceMaker::Theorem &);

/// Returns substitutions which cause _to_freshen to not
/// conflict with _against
Subs freshen(const std::set<ASTNode> &_to_freshen,
             const std::set<ASTNode> &_against);
