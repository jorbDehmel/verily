/**
 * @brief The trusted portion of verily. This relies on the C++
 * standard library!
 */

#pragma once

#include <compare>
#include <list>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

static_assert(__cplusplus >= 2020'00ULL,
              "C++ 2020 or later required");

/// A token with metadata about its type and location
struct Token {
  /// Construct a token
  Token(const std::string &_t, const std::string &_f,
        const size_t &_l, const size_t &_c)
      : text(_t), file(_f), line(_l), col(_c) {
  }

  /// Construct a token
  Token(const Token &_tok, const std::string &_t)
      : text(_t), file(_tok.file), line(_tok.line),
        col(_tok.col) {
  }

  /// For comparison
  bool operator==(const Token &_other) const noexcept;

  /// For STL
  std::strong_ordering
  operator<=>(const Token &_other) const noexcept;

  /// The text at this file location
  std::string text = "";

  /// The file this token came from
  std::string file = "N/A";

  /// The line within the file
  size_t line = 0;

  /// The column within the line within the file
  size_t col = 0;
};

/// A single node in an Abstract Syntax Tree (AST)
struct ASTNode {
  /// Construct with some text and children
  ASTNode(const Token &_text = Token("", "NULL", 0, 0),
          const std::vector<ASTNode> &_children = {});

  /// For STL
  std::strong_ordering
  operator<=>(const ASTNode &_other) const noexcept;

  /// For comparison
  bool
  operator==(const ASTNode &_other) const noexcept = default;

  /// True iff this node matches the other or any of its
  /// children do
  bool contains(const ASTNode &_what) const noexcept;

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

  /// Returns true iff _to_examine is of the form _form with
  /// free variables _free_variables (whose substitutions are
  /// logged in _substitutions).
  bool is_of_form(const ASTNode &_form,
                  std::set<ASTNode> &_free_variables,
                  std::list<std::pair<ASTNode, ASTNode>>
                      &_substitutions) const;

  /// The text of this node
  Token text;

  /// The children of this node
  std::vector<ASTNode> children;
};

/// A list of substitutions
using Subs = std::list<std::pair<ASTNode, ASTNode>>;

/// Returns substitutions which cause _to_freshen to not
/// conflict with _against
Subs freshen(const std::set<ASTNode> &_to_freshen,
             const std::set<ASTNode> &_against);

/// If all the requirements are met, the consequences are
/// implied
struct InferenceRule {
  InferenceRule(const std::set<ASTNode> &_fvs,
                const std::vector<ASTNode> &_reqs,
                const ASTNode &_cons)
      : free_variables(_fvs), requirements(_reqs),
        consequence(_cons) {
  }

  /// Needed for stl
  InferenceRule() = default;

  /// For comparison
  bool
  operator==(const InferenceRule &) const noexcept = default;

  /// For STL
  std::strong_ordering
  operator<=>(const InferenceRule &) const noexcept = default;

  /// The free variables over both the requirements and
  /// the consequence
  std::set<ASTNode> free_variables;

  /// The things which must be known theorems
  std::vector<ASTNode> requirements;

  /// Given the requirements over some substitutions, derive
  /// this theorem
  ASTNode consequence;

  /// Return all terms reachable in one rewrite. This will throw
  /// if the rule is not unary!
  std::set<ASTNode> rewrite(const ASTNode &_upon) const;

  /// Replace all instances of the given key with the given
  /// value
  InferenceRule replace(const ASTNode &_key,
                        const ASTNode &_value) const noexcept;

  /// `replace`, but for a bunch of pairs in a row
  InferenceRule replace(const Subs &_subs) const noexcept;

  /// A more general version of apply which operates on one
  /// argument at a time. Throws on match failure or if
  /// _position is out of range.
  std::optional<InferenceRule>
  partial_apply(const size_t &_position, const ASTNode &_value,
                Subs &_subs) const noexcept;

  /// Repeated partial_apply
  std::optional<InferenceRule> partial_apply(
      const std::list<std::pair<size_t, ASTNode>> &_args,
      Subs &_subs) const noexcept;

protected:
  /// Same as partial_apply, but without freshening first
  std::optional<InferenceRule>
  partial_apply_no_freshening(const size_t &_position,
                              const ASTNode &_value,
                              Subs &_subs) const noexcept;

  /// Get a list of all places where a rewrite would work in _t
  std::list<std::list<size_t>> get_rewrite_locations(
      const ASTNode &_t,
      const std::list<size_t> &_cur_pos) const;
};

/// The ways we can derive a theorem. This is used by the
/// secondary proof system.
using Proof =
    std::variant<struct ApplicationStep,
                 struct InstantiationStep, struct RewriteStep,
                 struct Assumption, struct AbstractionStep,
                 struct Axiom>;

/// A fact (with proof)
struct Theorem {
  /// The thing that is known
  InferenceRule thm;

  /// How it is known
  std::shared_ptr<Proof> pf;
};

/// Proof by rule application
struct ApplicationStep {
  /// The rule beforehand
  Theorem r;

  /// Which antecedent it targets
  size_t arg_index;

  /// What the rule was applied to
  Theorem arg;
};

/// Proof by rule rewriting
struct RewriteStep {
  /// The rule to be used
  Theorem r;

  /// What the rule was applied to
  Theorem arg;
};

/// Proof by rule instantiation
struct InstantiationStep {
  /// The rule beforehand
  Theorem r;

  /// Which free variable was replaced
  ASTNode fv;

  /// The thing the fv was replaced by
  ASTNode replacement;
};

/// Proof by lemma / abstraction
struct AbstractionStep {
  /// The rule AFTERWARDS
  InferenceRule r;

  /// Proof of the consequent, given the antecedents
  std::shared_ptr<Proof> pf;
};

/// Proof by axiom
struct Axiom {
  /// The thing assumed
  InferenceRule value;
};

/// Proof by assumption (this is used within abstractions)
struct Assumption {
  /// The thing assumed
  InferenceRule value;
};

/// Check a proof
void check_proof(
    const InferenceRule &_thm,
    const std::shared_ptr<Proof> &_pf,
    const std::set<InferenceRule> &_assumptions = {});
