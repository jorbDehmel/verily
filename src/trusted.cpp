#include "trusted.hpp"

#include <algorithm>
#include <cassert>
#include <filesystem>
#include <functional>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <vector>

/// Rename variables of _to_freshen such that none of them are
/// (a) variables of _against, and (b) functions of _sigma.
/// _unfreshening_subs is set such that the result can be
/// converted back with it.
InferenceRule freshen(const InferenceRule &_to_freshen,
                      const ASTNode &_against) {
  InferenceRule out = _to_freshen;
  for (const auto &v : _to_freshen.free_variables) {
    auto tmp = v;
    while (_against.contains(tmp)) {
      tmp = ASTNode(Token(tmp.text, "prime"), {tmp});
    }
    if (tmp != v) {
      out = out.replace(v, ASTNode(tmp));
    }
  }
  return out;
}

Token TokenStream::expect(std::set<std::string> what) {
  const auto cur_tok = cur();
  if (!what.contains(cur_tok.text)) {
    std::stringstream what_ss;
    what_ss << "{";
    bool first = true;
    for (const auto &s : what) {
      if (first) {
        first = false;
      } else {
        what_ss << ", ";
      }
      what_ss << '"' << s << '"';
    }
    what_ss << "}";

    throw std::runtime_error(
        "Expected " + what_ss.str() + ", but saw " +
        cur_tok.text + " at " + cur_tok.file.string() + ":" +
        std::to_string(cur_tok.line) + "." +
        std::to_string(cur_tok.col));
  }
  next();
  return cur_tok;
}

bool ASTNode::operator==(const ASTNode &_other) const noexcept {
  if (text != _other.text ||
      children.size() != _other.children.size()) {
    return false;
  }
  for (uint i = 0; i < children.size(); ++i) {
    if (children[i] != _other.children[i]) {
      return false;
    }
  }
  return true;
}

bool ASTNode::contains(const ASTNode &_what) const noexcept {
  if (*this == _what) {
    return true;
  }
  for (const auto &child : children) {
    if (child.contains(_what)) {
      return true;
    }
  }
  return false;
}

bool ASTNode::contains(
    const std::string &_what) const noexcept {
  if (text.text == _what) {
    return true;
  }
  for (const auto &child : children) {
    if (child.contains(_what)) {
      return true;
    }
  }
  return false;
}

ASTNode
ASTNode::replace(const ASTNode &_to_replace,
                 const ASTNode &_replace_with) const noexcept {
  if (*this == _to_replace) {
    return _replace_with;
  }
  ASTNode out(text);
  for (const auto &child : children) {
    out.children.push_back(
        child.replace(_to_replace, _replace_with));
  }
  return out;
}

ASTNode ASTNode::replace(
    const std::list<std::pair<ASTNode, ASTNode>> &_replacements)
    const noexcept {
  for (const auto &p : _replacements) {
    if (*this == p.first) {
      return p.second;
    }
  }
  ASTNode out(text);
  for (const auto &child : children) {
    out.children.push_back(child.replace(_replacements));
  }
  return out;
}

std::ostream &operator<<(std::ostream &_strm,
                         const ASTNode &_node) {
  if (_node.children.empty()) {
    _strm << _node.text.text;
  } else {
    _strm << "(" << _node.text.text;
    for (const auto &child : _node.children) {
      _strm << " " << child;
    }
    _strm << ")";
  }
  return _strm;
}

bool ASTNode::is_of_form(const ASTNode &_form,
                         std::set<ASTNode> &_free_variables,
                         std::list<std::pair<ASTNode, ASTNode>>
                             &_substitutions) const {
  for (const auto &p : _substitutions) {
    if (p.first == _form) {
      return *this == p.second;
    }
  }
  if (_free_variables.contains(_form)) {
    _substitutions.push_back({_form, *this});
    _free_variables.erase(_form);
    return true;
  }
  if (text != _form.text ||
      children.size() != _form.children.size()) {
    return false;
  }
  for (uint child = 0; child < children.size(); ++child) {
    if (!children.at(child).is_of_form(_form.children.at(child),
                                       _free_variables,
                                       _substitutions)) {
      return false;
    }
  }
  return true;
}

std::optional<ASTNode>
InferenceRule::try_apply(const std::vector<ASTNode> &_premises,
                         std::list<std::pair<ASTNode, ASTNode>>
                             &_subs) const noexcept {
  if (_premises.size() != requirements.size()) {
    return {};
  }

  ASTNode cons = consequence;
  std::vector<ASTNode> reqs = requirements;

  // Rename so that no free variables occur as literals in any
  // premise
  std::set<ASTNode> fvs;
  for (const auto &fv : free_variables) {
    ASTNode to_add = fv;
    // This must halt, since an AST can only contain finitely
    // many subtrees
    while (std::any_of(_premises.begin(), _premises.end(),
                       [&](const ASTNode &prem) -> bool {
                         return prem.contains(to_add);
                       })) {
      const auto old = to_add;
      to_add = ASTNode(Token(old.text, "prime"), {old});
      for (size_t i = 0; i < reqs.size(); ++i) {
        reqs[i] = reqs[i].replace(old, to_add);
      }
      cons = cons.replace(old, to_add);
    }
    fvs.insert(to_add);
  }

  // Do actual application
  for (size_t i = 0; i < _premises.size(); ++i) {
    const auto corresponding_requirement = reqs.at(i);
    const auto thm = _premises.at(i);
    if (!thm.is_of_form(
            corresponding_requirement.replace(_subs), fvs,
            _subs)) {
      return {};
    }
  }

  // No FVS can remain
  if (!fvs.empty()) {
    return {};
  }

  return cons.replace(_subs);
}

ASTNode InferenceRule::apply(
    const std::vector<ASTNode> &_premises) const {
  const auto res = try_apply(_premises);
  if (!res.has_value()) {
    std::cerr << "Failed to apply " << *this << " to premises";
    for (const auto &p : _premises) {
      std::cerr << ' ' << p;
    }
    std::cerr << '\n';
    throw std::runtime_error("Malformed rule application");
  }
  return res.value();
}

std::ostream &operator<<(std::ostream &_strm,
                         const InferenceRule &_thm) {
  if (!_thm.free_variables.empty()) {
    _strm << "For all {";
    bool first = true;
    for (const auto &fv : _thm.free_variables) {
      if (first) {
        first = false;
      } else {
        _strm << ", ";
      }
      _strm << fv;
    }
    _strm << "}: ";
  }

  if (!_thm.requirements.empty()) {
    bool first = true;
    for (const auto &premise : _thm.requirements) {
      if (first) {
        first = false;
      } else {
        _strm << ", ";
      }
      _strm << premise;
    }
    std::cout << " ";
  }

  _strm << "|- " << _thm.consequence;
  if (_thm.proof.has_value()) {
    _strm << " (by " << _thm.proof.value() << ")";
  } else {
    _strm << " (axiom)";
  }
  return _strm;
}

std::optional<InferenceRule> InferenceRule::partial_apply(
    const size_t &_position,
    const ASTNode &_value) const noexcept {
  InferenceRule out;
  std::list<std::pair<ASTNode, ASTNode>> subs;
  for (const auto &fv : free_variables) {
    ASTNode to_add = fv;
    while (_value.contains(to_add)) {
      to_add = ASTNode(Token(to_add.text, "prime"), {to_add});
    }
    if (fv != to_add) {
      subs.push_back({fv, to_add});
    }
    out.free_variables.insert(to_add);
  }
  if (_position >= requirements.size() ||
      !_value.is_of_form(requirements.at(_position),
                         out.free_variables, subs)) {
    // std::cerr << "Argument " << _value
    //           << " failed to be of proper form for position "
    //           << _position << " of rule " << *this << '\n';
    // std::cerr << "With existing substitutions:\n";
    // for (const auto &sub : subs) {
    //   std::cerr << " - " << sub.first << " |-> " <<
    //   sub.second
    //             << '\n';
    // }
    return {};
  }
  for (size_t i = 0; i < requirements.size(); ++i) {
    if (i != _position) {
      out.requirements.push_back(
          requirements.at(i).replace(subs));
    }
  }
  out.consequence = consequence.replace(subs);
  out.proof =
      ASTNode(Token(_value.text, "PARTIAL_APPLY"),
              {
                  to_ASTNode(_value.text),
                  Token(_value.text, std::to_string(_position)),
                  _value,
              });
  return out;
}

InferenceRule InferenceRule::partial_instantiate(
    const ASTNode &_generic_to_replace,
    const ASTNode &_value) const {
  if (!free_variables.contains(_generic_to_replace)) {
    throw std::runtime_error(
        "Invalid generic for partial instantiation");
  }

  InferenceRule out;
  std::list<std::pair<ASTNode, ASTNode>> subs = {
      {_generic_to_replace, _value}};
  for (const auto &fv : free_variables) {
    ASTNode to_add = fv;
    while (_value.contains(to_add)) {
      to_add = ASTNode(Token(to_add.text, "prime"), {to_add});
    }
    if (fv != to_add) {
      subs.push_back({fv, to_add});
    }
    if (fv != _generic_to_replace) {
      out.free_variables.insert(to_add);
    } else if (to_add != fv) {
      throw std::runtime_error("Invalid partial instantiation: "
                               "Free variable conflict");
    }
  }

  for (const auto &requirement : requirements) {
    out.requirements.push_back(requirement.replace(subs));
  }
  out.consequence = consequence.replace(subs);
  out.proof = ASTNode(Token(_value.text, "PARTIAL_INSTANTIATE"),
                      {
                          to_ASTNode(_value.text),
                          _generic_to_replace,
                          _value,
                      });
  return out;
}

InferenceRule
InferenceRule::replace(const ASTNode &_key,
                       const ASTNode &_value) const noexcept {
  InferenceRule out;
  out.free_variables = free_variables;
  if (out.free_variables.contains(_key)) {
    out.free_variables.erase(_key);
  }
  out.consequence = consequence.replace(_key, _value);
  for (const auto &r : requirements) {
    out.requirements.push_back(r.replace(_key, _value));
  }
  return out;
}

std::optional<ASTNode>
ASTNode::get(const std::list<size_t> &_pos) const noexcept {
  if (_pos.empty()) {
    return *this;
  }
  const auto arg_index = _pos.front();
  auto next = _pos;
  next.pop_front();
  if (arg_index >= children.size()) {
    return {};
  }
  return children.at(arg_index).get(next);
}

ASTNode ASTNode::set(const std::list<size_t> &_pos,
                     const ASTNode &_value) const {
  if (_pos.empty()) {
    return _value;
  }
  const auto arg_index = _pos.front();
  auto next = _pos;
  next.pop_front();
  if (arg_index >= children.size()) {
    throw std::runtime_error("Invalid position");
  }

  ASTNode out = *this;
  for (size_t i = 0; i < children.size(); ++i) {
    if (i == arg_index) {
      out.children.push_back(children.at(i).set(next, _value));
    } else {
      out.children.push_back(children.at(i));
    }
  }
  return out;
}

ASTNode InferenceRule::rewrite(const ASTNode &_upon,
                               bool &_did_something) const {
  if (requirements.empty()) {
    throw std::runtime_error(
        "Cannot use nullary rule in rewrite!");
  } else if (requirements.size() > 1) {
    throw std::runtime_error(
        "Cannot use rule with > 1 antecedents in rewrite!");
  }

  const auto fresh = freshen(*this, _upon);
  const auto res = fresh.get_rewrite_locations(_upon, {});
  if (res.size() == 0) {
    throw std::runtime_error("Failed rewrite");
  } else if (res.size() > 1) {
    std::cerr
        << "WARNING: Rewrite is ambiguous! Choosing first\n";
  }

  const auto pos = res.front();
  const auto input = _upon.get(pos);
  if (!input.has_value()) {
    throw std::runtime_error(
        "Internal error: Invalid rewrite position!");
  }

  std::list<std::pair<ASTNode, ASTNode>> subs;
  const auto application_res =
      fresh.try_apply({input.value()}, subs);

  if (!application_res.has_value()) {
    throw std::runtime_error(
        "Internal error: Rewrite pos is not a match!");
  }

  return _upon.replace(subs).set(pos, application_res.value());
}

/// Get a list of all places where a rewrite would work in _t
std::list<std::list<size_t>>
InferenceRule::get_rewrite_locations(
    const ASTNode &_t,
    const std::list<size_t> &_cur_pos) const {
  std::list<std::list<size_t>> out;
  std::list<std::pair<ASTNode, ASTNode>> subs;
  const auto application_res = try_apply({_t}, subs);
  if (application_res.has_value()) {
    out.push_back(_cur_pos);
  }

  for (size_t i = 0; i <= _t.size(); ++i) {
    auto new_pos = _cur_pos;
    new_pos.push_back(i);
    for (const auto &l :
         get_rewrite_locations(_t.at(i), new_pos)) {
      out.push_back(l);
    }
  }

  return out;
}

const InferenceMaker::Theorem
InferenceMaker::get_theorem_by_name(
    const std::string &_name) const {
  for (auto rit = frames.rbegin(); rit != frames.rend();
       ++rit) {
    for (const auto &p : rit->theorems) {
      if (p.first.text == _name) {
        return p.second;
      }
    }
  }
  throw std::runtime_error("Unknown theorem '" + _name + "'");
}

const InferenceMaker::Theorem
InferenceMaker::get_theorem_by_value(
    const ASTNode &_thm) const {
  for (auto rit = frames.rbegin(); rit != frames.rend();
       ++rit) {
    for (const auto &p : rit->theorems) {
      if (p.second.free_variables.empty() &&
          p.second.requirements.empty() &&
          p.second.consequence == _thm) {
        return p.second;
      }
    }
  }
  std::cerr << "Offender: " << _thm << '\n';
  throw std::runtime_error("Failed to find theorem");
}

bool InferenceMaker::has(const ASTNode &_what) const noexcept {
  for (auto rit = frames.rbegin(); rit != frames.rend();
       ++rit) {
    for (const auto &p : rit->theorems) {
      if (p.second.consequence == _what &&
          p.second.requirements.empty()) {
        return true;
      }
    }
  }
  return false;
}

void InferenceMaker::add_assumption(
    const Token &_name, const ASTNode &_what) noexcept {
  const Token name = Token(_name, fix_name(_name.text, "h"));
  frames.back().theorems[name] = Theorem({}, {}, _what, {});
  if (debug) {
    std::cout << "Added assumption: " << _what << "\n\n";
  }
}

const InferenceMaker::Theorem
InferenceMaker::add_theorem(const Token &_name,
                            const Theorem &_thm) {
  const Token name = Token(_name, fix_name(_name.text, "t"));
  frames.back().theorems[_name] = _thm;
  close_goal(_thm.consequence);
  if (debug) {
    std::cout << "Derived theorem " << _thm << "\n\n";
  }
  return _thm;
}

std::optional<InferenceMaker::Theorem>
InferenceMaker::construct_proof(const ASTNode &_goal,
                                const ASTNode &_proof,
                                const Token &_name) {
  if (debug) {
    std::cout << "Checking if " << _proof << " proves " << _goal
              << '\n';
  }

  open_goal(_goal);
  if (_proof.text.text != "PROOF") {
    throw std::runtime_error(
        "Cannot construct proof from block with label '" +
        _proof.text.text + "'!");
  }

  // Check proof
  for (const auto &pf : _proof.children) {
    if (frames.back().goals.empty() && pf.text.text != "LS") {
      std::cerr << "WARNING: No goals remain! Ignoring " << pf
                << "\n";
      continue;
    }

    const auto p = pf.text.text;
    if (p == "FORWARD") {
      const auto rule_name = pf.at(0).text;
      const auto on = pf.at(1);
      const auto as = pf.at(2);
      const auto rule = get_theorem_by_name(rule_name.text);
      std::list<std::pair<size_t, ASTNode>> args;
      std::vector<ASTNode> antecedent_pfs;
      size_t i = 0;
      for (const auto &arg : on.children) {
        if (arg != ASTNode(Token("_", "", 0, 0))) {
          const auto thm = get_theorem_by_name(arg.text.text);

          if (!thm.free_variables.empty() ||
              !thm.requirements.empty()) {
            throw std::runtime_error(
                "Cannot use rule (EG with generics and/or "
                "antecedents) as antecedent in application!");
          }

          antecedent_pfs.push_back(thm.proof.value_or(
              ASTNode(Token(rule_name, "ASSUMPTION"))));
          args.push_back({i, thm.consequence});
        }
        ++i;
      }

      const auto res_opt = rule.partial_apply(args);
      if (!res_opt.has_value()) {
        throw std::runtime_error("Invalid application!");
      }
      const auto res = res_opt.value();
      add_theorem(Token(rule_name, as.empty()
                                       ? fresh_with_prefix("l")
                                       : as.at(0).text.text),
                  res);
    } else if (p == "SWEEP") {
      // Apply everything to everything for some number of
      // rounds
      std::cout
          << "WARNING: Invoking sweep! You should "
             "replace this with explicit fw statements!\n";

      const std::function<bool(
          const InferenceRule &,
          const std::list<std::pair<Token, Theorem>> &,
          const Token &, const std::vector<ASTNode> &)>
          apply_all =
              [&](const InferenceRule &_r,
                  const std::list<std::pair<Token, Theorem>>
                      _facts,
                  const Token &_rule_name,
                  const std::vector<ASTNode> &_antecedents)
          -> bool {
        if (_r.requirements.empty()) {
          const auto thm = _r.consequence;
          if (has(thm)) {
            return false;
          }
          add_theorem(
              Token(_rule_name, fresh_with_prefix("s")),
              Theorem({}, {}, thm,
                      ASTNode(_rule_name, _antecedents)));
          return true;
        }
        bool out = false;
        for (const auto &fact : _facts) {
          // Replace first antecedent with this fact if
          // possible. If not, continue.
          std::set<ASTNode> fvs = _r.free_variables;
          std::list<std::pair<ASTNode, ASTNode>> subs;
          if (fact.second.consequence.is_of_form(
                  _r.requirements.front(), fvs, subs)) {
            // Adjust rule
            InferenceRule modified_rule;
            modified_rule.consequence =
                _r.consequence.replace(subs);
            modified_rule.free_variables = fvs;
            for (size_t i = 1; i < _r.requirements.size();
                 ++i) {
              modified_rule.requirements.push_back(
                  _r.requirements.at(i).replace(subs));
            }

            // Recurse
            std::vector<ASTNode> modified_antecedents =
                _antecedents;
            modified_antecedents.push_back(
                fact.second.consequence);
            out |= apply_all(modified_rule, _facts, _rule_name,
                             modified_antecedents);
          }
        }
        return out;
      };

      const auto n = pf.at(0).text.text;
      bool inf = false;
      size_t rounds = 0;
      if (n == "inf") {
        inf = true;
      } else {
        try {
          rounds = std::stoull(n);
        } catch (...) {
          throw std::runtime_error(
              "Invalid argument '" + n +
              "' to sweep: Must be a number or inf");
        }
      }

      bool progress = true;
      for (size_t cur_round = 0;
           (inf || cur_round < rounds) && progress;
           ++cur_round) {
        const auto facts = get_all_facts();
        for (const auto &rule : facts) {
          // Apply to all combinations of facts
          progress |=
              apply_all(rule.second, facts, rule.first, {});
        }

        // Note: Sweep never changes the goal
        if (has(_goal)) {
          std::cout << "WARNING: Halting sweep after "
                    << cur_round << '\n';
          break;
        }
      }
    } else if (p == "REWRITE") {
      const auto rule_name = pf.at(0).text;
      const auto on = pf.at(1).at(0).text.text;
      const auto as = pf.at(2);
      const auto rule = get_theorem_by_name(rule_name.text);
      bool did_something = false;
      const auto ante = get_theorem_by_name(on);
      const auto res =
          rule.rewrite(ante.consequence, did_something);
      if (!did_something) {
        std::cerr << "Failed to rewrite " << ante.consequence
                  << " with rule " << rule_name << ' ' << rule
                  << '\n';
        throw std::runtime_error("Failed rewrite");
      }
      const Theorem t({}, {}, res, pf);
      add_theorem(Token(rule_name, as.empty()
                                       ? fresh_with_prefix("l")
                                       : as.at(0).text.text),
                  t);
    } else if (p == "BACKWARD") {
      const auto rule_name = pf.at(0).text;
      const auto rule = get_theorem_by_name(rule_name.text);
      const auto cur_goal = frames.back().goals.front();
      backward_apply(rule_name, rule, cur_goal);
    } else if (p == "WTS") {
      const auto goal = pf.at(0);
      const auto proof = pf.at(1);
      construct_proof(
          goal, proof,
          Token(goal.text, fresh_with_prefix("wts")));
    } else if (p == "THEOREM") {
      const auto over = pf.at(0);
      const auto given = pf.at(1);
      const auto deduce = pf.at(2);
      const auto proof = pf.at(3);
      const auto name = pf.at(4).text;
      const auto real_name =
          name.text == ""
              ? Token(deduce.text, fresh_with_prefix("t"))
              : name;
      std::set<ASTNode> fvs;
      for (const auto &v : over.children) {
        fvs.insert(v);
      }
      push(fvs);
      for (const auto &assumption : given.children) {
        add_assumption(Token(real_name, fresh_with_prefix("h")),
                       assumption);
      }
      construct_proof(deduce.at(0), proof, real_name);
      pop();
    } else if (p == "HAVE") {
      const auto name = pf.at(0).text;
      const auto proving = pf.at(1);
      add_theorem(Token(name, fix_name(name.text, "have")),
                  get_theorem_by_value(proving));
    } else if (p == "USE") {
      // use ... as ... in ... as ...
      const auto vk_pairs = pf.at(0).children;
      const auto rule_name = pf.at(1).text;
      const auto new_name = pf.at(2).text;

      // Note that we switched order here
      std::list<std::pair<ASTNode, ASTNode>> kv_pairs;
      for (const auto &child : vk_pairs) {
        kv_pairs.push_back({child.at(1), child.at(0)});
      }
      const auto rule = get_theorem_by_name(rule_name.text);
      const auto res = rule.partial_instantiate(kv_pairs);
      add_theorem(
          Token(new_name, fix_name(new_name.text, "have")),
          res);
    }

    else if (p == "SORRY") {
      std::cerr << "WARNING: Using 'sorry' to close goal "
                << _goal << "!\n";
      Theorem t;
      t.consequence = _goal;
      t.proof = ASTNode(Token(_goal.text, "SORRY"));
      add_theorem(Token(_goal.text, fresh_with_prefix("sorry")),
                  t);
    }

    if (p == "LS" || debug) {
      std::cout << "ls at " << pf.text.file << ":"
                << pf.text.line << "." << pf.text.col << "\n";
      ls();
    }
  }

  // We must have proven it by now
  std::optional<Theorem> thm;
  if (has(_goal)) {
    thm = get_theorem_by_value(_goal);
  } else {
    const auto tok = _proof.text;
    std::cerr << "Unsolved goal: " << _goal
              << " at end of proof beginning at " << tok.file
              << ":" << tok.line << "." << tok.col << '\n';
    throw std::runtime_error("Proof does not solve its goal");
  }
  add_theorem(_name, *thm);
  return *thm;
}

void InferenceMaker::backward_apply(const Token &_name,
                                    const InferenceRule &_rule,
                                    const ASTNode &_goal) {
  // If _what is of the form of the implication of the rule
  auto free_variables = _rule.free_variables;
  std::list<std::pair<ASTNode, ASTNode>> substitutions;
  if (_goal.is_of_form(_rule.consequence, free_variables,
                       substitutions)) {
    if (!free_variables.empty()) {
      if (debug) {
        std::cout << "Remaining FVs:";
        for (const auto &fv : free_variables) {
          std::cout << ' ' << fv;
        }
        std::cout << ", skipping " << _rule << " when WTS "
                  << _goal << "\n";
      }
      throw std::runtime_error(
          "Failed to resolve all free variables in 'backward'");
    }

    if (debug) {
      std::cout << "Trying rule: " << _rule << "\n";
    }

    std::vector<ASTNode> replaced_requirements;
    std::vector<ASTNode> partial_subproofs;
    for (const auto &to_prove_schema : _rule.requirements) {
      const auto to_prove =
          to_prove_schema.replace(substitutions);
      replaced_requirements.push_back(to_prove);
      partial_subproofs.push_back(
          ASTNode(Token(_name, "THEOREM"),
                  {to_prove, Token(_name, "REPLACE_ME")}));
    }

    Theorem t(
        {}, {}, _goal,
        ASTNode(
            Token(_name, "THEOREM"),
            {_goal, ASTNode(Token(_name, "APPLICATION"),
                            {_rule.to_ASTNode(_name),
                             ASTNode(Token(_name, "_"),
                                     {partial_subproofs})})}));
    add_theorem(Token(_name, fresh_with_prefix("bw")), t);

    assert(replaced_requirements.size() ==
           _rule.requirements.size());

    // These are our new goals
    close_goal(_goal);
    for (const auto &goal : replaced_requirements) {
      open_goal(goal);
    }
    return;
  }

  // Error!
  std::cerr << "Failed backward pattern match:\n"
            << "Expected: " << _goal << "\n"
            << "Observed: "
            << _rule.consequence.replace(substitutions)
            << "\nwith remaining free variables [";
  for (const auto &fv : free_variables) {
    std::cerr << ' ' << fv;
  }
  std::cerr << " ]\n";
  throw std::runtime_error("Failed backward rewrite");
}

void InferenceMaker::ls() const noexcept {
  uint i = 0;
  for (const auto &frame : frames) {
    std::cout << "Frame " << i << ":\n";
    ++i;
    for (const auto &p : frame.theorems) {
      std::cout << "  " << p.first << ": " << p.second << '\n';
    }
    if (!frame.goals.empty()) {
      std::cout << "  Goals: ";
      bool first = true;
      for (const auto &p : frame.goals) {
        if (first) {
          first = false;
        } else {
          std::cout << ", ";
        }
        std::cout << p;
      }
      std::cout << "\n";
    }
  }
  if (!frames.back().goals.empty()) {
    std::cout << "Current goal: " << frames.back().goals.front()
              << "\n";
  }
}

std::list<std::pair<Token, InferenceMaker::Theorem>>
InferenceMaker::get_all_facts() const noexcept {
  std::list<std::pair<Token, InferenceMaker::Theorem>> out;
  for (const auto &frame : frames) {
    for (const auto &p : frame.theorems) {
      out.push_back(p);
    }
  }
  return out;
}

bool InferenceMaker::name_is_used(
    const std::string &_name) const noexcept {
  for (const auto &frame : frames) {
    for (const auto &entry : frame.theorems) {
      if (entry.first.text == _name) {
        return true;
      }
    }
  }
  return false;
}

std::string InferenceMaker::fresh_with_prefix(
    const std::string &_prefix) const noexcept {
  size_t i = 0;
  while (name_is_used(_prefix + std::to_string(i))) {
    ++i;
  }
  return _prefix + std::to_string(i);
}

std::string InferenceMaker::fix_name(
    const std::string &_name,
    const std::string &_prefix) const noexcept {
  if (_name == "NULL") {
    return fresh_with_prefix(_prefix);
  }
  return _name;
}

void InferenceMaker::check_proof(const Theorem &_thm) {
  const std::function<void(const ASTNode &, const ASTNode &)>
      check_subproof = [&](const ASTNode &_goal,
                           const ASTNode &_pf) {
        if (debug) {
          std::cout << "Checking if " << _pf << " proves "
                    << _goal << "\n";
        }

        if (_pf.text.text != "THEOREM") {
          std::cerr << "Current goal: " << _goal
                    << "\nCurrent proof: " << _pf << "\n";
          throw std::runtime_error(
              "Malformed proof in proof check: Expected "
              "'THEOREM', but saw '" +
              _pf.text.text + "'");
        } else if (_pf.size() != 2) {
          std::cerr << "Current goal: " << _goal
                    << "\nCurrent proof: " << _pf << "\n";
          throw std::runtime_error(
              "Malformed proof in proof check: 'THEOREM' node "
              "had wrong number of children");
        } else if (_pf.at(0) != _goal) {
          std::cerr << "Current goal is " << _goal
                    << ", but proof " << _pf
                    << " claims to prove " << _pf.at(0) << '\n';
          throw std::runtime_error(
              "Malformed proof in proof check: Goal mismatch!");
        }

        const auto pf = _pf.at(1);

        if (pf.text.text == "ASSUMPTION") {
          for (const auto &antecedent : _thm.requirements) {
            if (antecedent == _goal) {
              return;
            }
          }

          std::cerr << "Current goal: " << _goal
                    << "\nCurrent proof: " << _pf << "\n";
          throw std::runtime_error(
              "Malformed proof in proof check: Claimed "
              "assumption not present in antecedents");
        }

        else if (pf.text.text == "APPLICATION") {
          if (pf.size() != 2 || pf.at(1).text.text != "_") {
            std::cerr << "Current goal: " << _goal
                      << "\nCurrent proof: " << _pf << "\n";
            throw std::runtime_error(
                "Malformed proof in proof check: 'APPLICATION' "
                "node is malformed");
          }

          const auto rule_pf = pf.at(0);
          const auto arg_pfs = pf.at(1).children;

          const InferenceRule rule =
              InferenceRule::from_ASTNode(rule_pf);
          check_proof(rule);

          if (rule.requirements.size() != arg_pfs.size()) {
            std::cerr << "Current goal: " << _goal
                      << "\nCurrent proof: " << _pf << "\n";
            throw std::runtime_error(
                "Malformed proof in proof check: Rule "
                "application has wrong number of args");
          }

          std::list<std::pair<ASTNode, ASTNode>> subs;
          auto fvs = rule.free_variables;
          if (!_goal.is_of_form(rule.consequence, fvs, subs)) {
            std::cerr << "Current goal: " << _goal
                      << "\nCurrent proof: " << _pf;
            throw std::runtime_error(
                "Malformed proof in proof check: Goal is not "
                "of proper form for rule application");
          }

          std::list<std::pair<ASTNode, ASTNode>> to_check;
          for (size_t i = 0; i < rule.requirements.size();
               ++i) {
            if (arg_pfs.at(i).at(0).is_of_form(
                    rule.requirements.at(i), fvs, subs)) {
              const auto arg_goal =
                  rule.requirements.at(i).replace(subs);
              if (debug) {
                std::cout << "Pattern-matched rule " << rule
                          << " against goal " << _goal
                          << " to get new goal " << i
                          << " w/ subs\n";
                for (const auto &p : subs) {
                  std::cout << p.first << " := " << p.second
                            << '\n';
                }
                std::cout << rule.requirements.at(i)
                          << " became " << arg_goal << '\n';
              }
              to_check.push_back({arg_goal, arg_pfs.at(i)});
            } else {
              std::cerr << "Current goal: " << _goal
                        << "\nCurrent proof: " << _pf;
              throw std::runtime_error(
                  "Malformed proof in proof check: Failed "
                  "argument pattern match");
            }
          }

          // Only now do we have all the substitutions
          for (const auto &p : to_check) {
            check_subproof(p.first.replace(subs), p.second);
          }
        }

        else {
          std::cerr << "Current goal: " << _goal
                    << "\nCurrent proof: " << _pf << "\n";
          throw std::runtime_error(
              "Malformed proof in proof check: Expected "
              "'ASSUMPTION' or 'APPLICATION', but saw '" +
              pf.text.text + "'");
        }
      };

  if (debug) {
    std::cout << "Checking pf " << _thm << '\n';
  }
  if (!_thm.proof.has_value()) {
    const auto facts = get_all_facts();
    bool saw = false;
    for (const auto &fact : facts) {
      if (fact.second == _thm) {
        saw = true;
        break;
      }
    }
    if (!saw) {
      throw std::runtime_error(
          "Cannot check proof for unknown axiom!");
    }
    return;
  }
  if (_thm.proof.value().contains("REPLACE_ME")) {
    std::cerr << "Offender: " << _thm << '\n';
    throw std::runtime_error(
        "Malformed proof: Backwards linkage error!");
  }
  check_subproof(_thm.consequence, _thm.proof.value());
}
