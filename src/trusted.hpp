/**
 * @brief The trusted portion of verily. This relies on the C++
 * standard library!
 */

#pragma once

#include <compare>
#include <filesystem>
#include <list>
#include <map>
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
  Token(const std::string &_t, const std::filesystem::path &_f,
        const uintmax_t &_l, const uintmax_t &_c)
      : text(_t), file(_f), line(_l), col(_c) {
  }

  /// Construct a token
  Token(const Token &_tok, const std::string &_t)
      : text(_t), file(_tok.file), line(_tok.line),
        col(_tok.col) {
  }

  /// For comparison
  bool operator==(const Token &_other) const noexcept;

  /// For hashing
  std::strong_ordering
  operator<=>(const Token &_other) const noexcept;

  /// The text at this file location
  std::string text = "";

  /// The file this token came from
  std::filesystem::path file = "N/A";

  /// The line within the file
  uintmax_t line = 0;

  /// The column within the line within the file
  uintmax_t col = 0;
};

/// A single node in an Abstract Syntax Tree (AST)
struct ASTNode {
  /// Construct with some text and children
  ASTNode(const Token &_text = Token("", "NULL", 0, 0),
          const std::vector<ASTNode> &_children = {});

  std::strong_ordering
  operator<=>(const ASTNode &_other) const noexcept;

  bool operator==(const ASTNode &_other) const noexcept;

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
  InferenceRule() {
  }

  bool
  operator==(const InferenceRule &) const noexcept = default;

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

/// A maker of inferences. It takes rules and axioms and deduces
/// theorems
class InferenceMaker {
public:
  /// Keeps all the info
  struct Frame {
    /// Generics
    std::set<ASTNode> generics;

    /// Statements which are known to be true (and proofs)
    std::map<Token, Theorem> theorems;

    /// Statements currently being proven
    std::list<ASTNode> goals;

    /// Goals which have been completely closed
    std::list<Theorem> closed_goals;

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

  /// Adds an assumption (different from axiom)
  void add_assumption(const Token &_name,
                      const InferenceRule &_what) noexcept;

  /// Adds an axiom
  void add_axiom(const Token &_name,
                 const InferenceRule &_what) noexcept;

  /// Gets a theorem by name
  Theorem get_theorem_by_name(const std::string &_name) const;

  /// Gets a theorem by theorem
  std::optional<Theorem> get_theorem_by_value(
      const InferenceRule &_thm) const noexcept;

  /// Get all facts from all existing frames. Returns a list of
  /// 2-tuples (name, theorem)
  std::list<std::pair<Token, Theorem>>
  get_all_facts() const noexcept;

  /// List everything
  void ls(std::ostream &) const noexcept;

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

  /// Find the theorem with the given value, then name it
  void name_theorem(const InferenceRule &_thm,
                    const Token &_name);

  /// Find the theorem with the existing name, then duplicate it
  /// under the new name
  void duplicate_theorem(const Token &_existing_name,
                         const Token &_new_name);

  /// Use a unary rule to rewrite some target and save the
  /// result
  void rewrite(const Token &_rule_name, const Token &_target,
               const Token &_as);

  /// Derive a new theorem by instantiating a single free
  /// variable in an existing one
  void partially_instantiate(const Token &_rule_name,
                             const ASTNode &_fv_to_replace,
                             const ASTNode &_replace_with,
                             const Token &_as);

  /// Derive a new theorem by partially applying one on another
  void partially_apply(const Token &_rule_name,
                       const size_t &_arg_index,
                       const Token &_arg_name,
                       const Token &_as);

private:
  /// Adds a theorem
  const Theorem add_theorem(const Token &_name,
                            const Theorem &_thm);

  /// Where all the data is stored
  std::list<Frame> frames = {Frame()};
};

/// Prints an AST node as an S-expression
std::ostream &operator<<(std::ostream &_strm,
                         const ASTNode &_node);

/// Print a rule
std::ostream &operator<<(std::ostream &, const InferenceRule &);

/// Print a theorem
std::ostream &operator<<(std::ostream &, const Theorem &);
