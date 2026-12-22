#pragma once

#include "trusted.hpp"
#include <map>
#include <ostream>

/// A maker of inferences. It takes rules and axioms and deduces
/// theorems
class InferenceMaker {
public:
  /// Keeps all the info
  struct Frame {
    /// The name to use for theorems when closing the frame
    Token name;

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
  void push(const Token &_name,
            const std::set<ASTNode> &_generics) noexcept;

  /// Pop the most recent frame (if there is one), adding its
  /// discoveries as rules WRT the current assumptions, FVs
  void pop();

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

/// Prints a theorem as JSON
void pf_to_json(std::ostream &_into, const Theorem &_thm);

/// Prints a theorem as latex
void pf_to_latex_inferrule(std::ostream &_into,
                           const Theorem &_thm);

/// Prints a theorem as latex
void pf_to_latex_fitch(std::ostream &_into,
                       const Theorem &_thm);
