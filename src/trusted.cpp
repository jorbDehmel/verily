#include "trusted.hpp"
#include <compare>
#include <iostream>
#include <string>
#include <variant>

template <typename T>
Subs freshen(const std::set<ASTNode> &_to_freshen,
             const T &_against) {
  Subs out;
  for (const auto &v : _to_freshen) {
    auto tmp = v;
    while (_against.contains(tmp) ||
           _to_freshen.contains(tmp)) {
      tmp = ASTNode(Token(tmp.text, "prime"), {tmp});
    }
    if (tmp != v) {
      out.push_back({v, tmp});
    }
  }
  return out;
}

bool Token::operator==(const Token &_other) const noexcept {
  return text == _other.text;
}

std::strong_ordering
Token::operator<=>(const Token &_other) const noexcept {
  return text <=> _other.text;
}

ASTNode::ASTNode(const Token &_text,
                 const std::vector<ASTNode> &_children)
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

std::strong_ordering
ASTNode::operator<=>(const ASTNode &_other) const noexcept {
  const auto text_cmp = (text <=> _other.text);
  if (text_cmp != std::strong_ordering::equal) {
    return text_cmp;
  }
  const auto size_cmp =
      (children.size() <=> _other.children.size());
  if (size_cmp != std::strong_ordering::equal) {
    return size_cmp;
  }
  for (size_t i = 0; i < children.size(); ++i) {
    const auto child_cmp =
        (children.at(i) <=> _other.children.at(i));
    if (child_cmp != std::strong_ordering::equal) {
      return child_cmp;
    }
  }
  return std::strong_ordering::equal;
}

InferenceRule
InferenceRule::replace(const Subs &_subs) const noexcept {
  InferenceRule out = *this;
  for (const auto &p : _subs) {
    out = out.replace(p.first, p.second);
  }
  return out;
}

std::optional<InferenceRule>
InferenceRule::partial_apply(const size_t &_position,
                             const ASTNode &_value,
                             Subs &_subs) const noexcept {
  // Freshen this rule
  const Subs freshening_subs = freshen(free_variables, _value);
  const InferenceRule fresh_rule = replace(freshening_subs);

  // Actual application
  Subs freshened_subs;
  const auto res = fresh_rule.partial_apply_no_freshening(
      _position, _value, freshened_subs);
  if (!res.has_value()) {
    return {};
  }

  // Fix substitutions
  Subs unfreshening;
  for (const auto &p : freshening_subs) {
    unfreshening.push_back({p.second, p.first});
  }
  for (const auto &old_fv : free_variables) {
    const auto fresh = old_fv.replace(freshening_subs);
    const auto image = fresh.replace(freshened_subs);
    const auto unfreshened = image.replace(unfreshening);
    if (old_fv != unfreshened) {
      _subs.push_back({old_fv, unfreshened});
    }
  }

  return res;
}

std::optional<InferenceRule> InferenceRule::partial_apply(
    const std::list<std::pair<size_t, ASTNode>> &_args,
    Subs &_subs) const noexcept {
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
    const auto res = out.partial_apply(pos, p.second, _subs);
    if (res.has_value()) {
      out = res.value();
    } else {
      return {};
    }
  }
  return out;
}

bool ASTNode::operator==(const ASTNode &_other) const noexcept {
  if (text.text != _other.text.text ||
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

ASTNode
ASTNode::replace(const Subs &_replacements) const noexcept {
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

bool ASTNode::is_of_form(const ASTNode &_form,
                         std::set<ASTNode> &_free_variables,
                         Subs &_substitutions) const {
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
  if (text.text != _form.text.text ||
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

std::optional<InferenceRule>
InferenceRule::partial_apply_no_freshening(
    const size_t &_position, const ASTNode &_value,
    Subs &_subs) const noexcept {
  auto new_fvs = free_variables;
  if (_position >= requirements.size()) {
    return {};
  } else if (!_value.is_of_form(requirements.at(_position),
                                new_fvs, _subs)) {
    return {};
  }
  std::vector<ASTNode> new_reqs;
  for (size_t i = 0; i < requirements.size(); ++i) {
    if (i != _position) {
      new_reqs.push_back(requirements.at(i).replace(_subs));
    }
  }
  auto new_cons = consequence.replace(_subs);
  return InferenceRule(new_fvs, new_reqs, new_cons);
}

InferenceRule
InferenceRule::replace(const ASTNode &_key,
                       const ASTNode &_value) const noexcept {
  auto new_fvs = free_variables;
  if (new_fvs.contains(_key)) {
    new_fvs.erase(_key);
    new_fvs.insert(_value);
  }
  const auto new_cons = consequence.replace(_key, _value);
  std::vector<ASTNode> new_reqs;
  for (const auto &r : requirements) {
    new_reqs.push_back(r.replace(_key, _value));
  }
  return InferenceRule(new_fvs, new_reqs, new_cons);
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

std::set<ASTNode>
InferenceRule::rewrite(const ASTNode &_upon) const {
  if (requirements.empty()) {
    throw std::runtime_error(
        "Cannot use nullary rule in rewrite!");
  } else if (requirements.size() > 1) {
    throw std::runtime_error(
        "Cannot use rule with > 1 antecedents in rewrite!");
  }

  const auto freshening = freshen(free_variables, _upon);
  const auto fresh = replace(freshening);

  const auto res = fresh.get_rewrite_locations(_upon, {});
  std::set<ASTNode> out;
  for (const auto &pos : res) {
    const auto input = _upon.get(pos);
    if (!input.has_value()) {
      throw std::runtime_error(
          "Internal error: Invalid rewrite position!");
    }

    Subs subs;
    const auto application_res =
        fresh.partial_apply(0, input.value(), subs);

    if (!application_res.has_value()) {
      throw std::runtime_error(
          "Internal error: Rewrite pos is not a match!");
    } else if (!application_res.value().requirements.empty() ||
               !application_res.value()
                    .free_variables.empty()) {
      throw std::runtime_error(
          "Rewrite must eliminate requirement and all free "
          "variables");
    }

    out.insert(_upon.replace(subs).set(
        pos, application_res.value().consequence));
  }

  return out;
}

/// Get a list of all places where a rewrite would work in _t
std::list<std::list<size_t>>
InferenceRule::get_rewrite_locations(
    const ASTNode &_t,
    const std::list<size_t> &_cur_pos) const {
  std::list<std::list<size_t>> out;
  Subs subs;
  const auto application_res = partial_apply(0, _t, subs);
  if (application_res.has_value()) {
    out.push_back(_cur_pos);
  }

  for (size_t i = 0; i < _t.children.size(); ++i) {
    auto new_pos = _cur_pos;
    new_pos.push_back(i);
    for (const auto &l :
         get_rewrite_locations(_t.children.at(i), new_pos)) {
      out.push_back(l);
    }
  }

  return out;
}

Theorem InferenceMaker::get_theorem_by_name(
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

std::optional<Theorem> InferenceMaker::get_theorem_by_value(
    const InferenceRule &_thm) const noexcept {
  for (auto rit = frames.rbegin(); rit != frames.rend();
       ++rit) {
    for (const auto &p : rit->theorems) {
      if (p.second.thm == _thm) {
        return p.second;
      }
    }
  }
  return {};
}

void InferenceMaker::add_assumption(
    const Token &_name, const InferenceRule &_what) noexcept {
  add_theorem(_name, Theorem(_what, std::make_shared<Proof>(
                                        Assumption(_what))));
}

void InferenceMaker::add_axiom(
    const Token &_name, const InferenceRule &_what) noexcept {
  add_theorem(_name, Theorem(_what, std::make_shared<Proof>(
                                        Axiom(_what))));
}

const Theorem InferenceMaker::add_theorem(const Token &_name,
                                          const Theorem &_thm) {
  const Token name = Token(_name, fix_name(_name.text, "t"));
  frames.back().theorems.insert_or_assign(name, _thm);

  // erase goal (if present)
  if (_thm.thm.free_variables.empty()) {
    bool did_something = false;
    std::erase_if(frames.back().goals,
                  [&](const ASTNode &entry) {
                    if (entry == _thm.thm.consequence) {
                      did_something = true;
                      return true;
                    }
                    return false;
                  });
    std::erase_if(
        frames.back().pending_goals,
        [&](const std::tuple<ASTNode, std::vector<ASTNode>,
                             Theorem> &entry) {
          if (InferenceRule({}, {}, std::get<0>(entry)) ==
              _thm.thm) {
            did_something = true;
            return true;
          }
          return false;
        });
    if (did_something) {
      frames.back().closed_goals.push_back(_thm);
    }
  }
  return _thm;
}

void InferenceMaker::backward_apply(const Token &_name,
                                    const Theorem &_rule,
                                    const ASTNode &_goal) {
  // If _what is of the form of the implication of the rule
  const auto rule = _rule.thm;
  auto fvs = rule.free_variables;
  Subs subs;
  if (_goal.is_of_form(rule.consequence, fvs, subs)) {
    if (!fvs.empty()) {
      throw std::runtime_error("Failed to resolve all free "
                               "variables in 'backward'");
    }

    std::vector<ASTNode> replaced_requirements;
    for (const auto &to_prove_schema : rule.requirements) {
      const auto to_prove = to_prove_schema.replace(subs);
      replaced_requirements.push_back(to_prove);
    }

    // Add as pending goal
    if (!replaced_requirements.empty()) {
      frames.back().pending_goals.push_back(
          {_goal, replaced_requirements, _rule});
    }

    // Remove non-pending version of goal
    std::erase_if(frames.back().goals,
                  [&](const ASTNode &entry) {
                    return entry == _goal;
                  });

    // Open new goals
    for (const auto &goal : replaced_requirements) {
      open_goal(goal);
    }
    return;
  }
  throw std::runtime_error("Failed backward rewrite");
}

void InferenceMaker::ls(std::ostream &_strm) const noexcept {
  uint i = 0;
  for (const auto &frame : frames) {
    _strm << "Frame " << i << ":\n";
    ++i;
    for (const auto &p : frame.theorems) {
      _strm << "  " << p.first << ": " << p.second.thm << '\n';
    }
    if (!frame.goals.empty()) {
      _strm << "  Goals: ";
      bool first = true;
      for (const auto &p : frame.goals) {
        if (first) {
          first = false;
        } else {
          _strm << ", ";
        }
        _strm << p;
      }
      _strm << "\n";
    }
  }
  if (!frames.back().goals.empty()) {
    _strm << "Current goal: " << frames.back().goals.front()
          << "\n";
  }
}

std::list<std::pair<Token, Theorem>>
InferenceMaker::get_all_facts() const noexcept {
  std::list<std::pair<Token, Theorem>> out;
  for (const auto &frame : frames) {
    for (const auto &p : frame.theorems) {
      out.push_back(p);
    }
  }
  return out;
}

std::string InferenceMaker::fresh_with_prefix(
    const std::string &_prefix) const noexcept {
  auto name_is_used = [&](const std::string &_name) {
    for (const auto &frame : frames) {
      for (const auto &entry : frame.theorems) {
        if (entry.first.text == _name) {
          return true;
        }
      }
    }
    return false;
  };

  size_t i = 0;
  while (name_is_used(_prefix + std::to_string(i))) {
    ++i;
  }
  return _prefix + std::to_string(i);
}

std::string InferenceMaker::fix_name(
    const std::string &_name,
    const std::string &_prefix) const noexcept {
  if (_name == "NULL" || _name.empty()) {
    return fresh_with_prefix(_prefix);
  }
  return _name;
}

void InferenceMaker::push(
    const std::set<ASTNode> &_generics) noexcept {
  frames.push_back(Frame{.generics = _generics});
}

void InferenceMaker::pop() {
  if (frames.size() > 1) {
    auto popped = frames.back();
    frames.pop_back();

    std::set<ASTNode> seen_assumptions;
    std::vector<ASTNode> frame_assumptions;
    for (const auto &p : popped.theorems) {
      const auto name = p.first;
      const auto thm = p.second;
      if (std::holds_alternative<Assumption>(*thm.pf)) {
        if (!thm.thm.requirements.empty() ||
            !thm.thm.free_variables.empty()) {
          throw std::runtime_error(
              "Assumption has non-empty antecedent: How did "
              "you even do that?");
        }
        if (seen_assumptions.contains(thm.thm.consequence)) {
          continue;
        }
        frame_assumptions.push_back(thm.thm.consequence);
        seen_assumptions.insert(thm.thm.consequence);
      }
    }

    for (const auto &g : popped.goals) {
      const auto res =
          get_theorem_by_value(InferenceRule({}, {}, g));
      if (!res.has_value()) {
        throw std::runtime_error(
            "Unresolved goal(s) at end of frame");
      }
    }

    for (const auto &p : popped.pending_goals) {
      const auto goal = std::get<0>(p);
      const auto pending_pf_of = std::get<1>(p);
      const auto r = std::get<2>(p);

      // Get pf of args. If they cannot be proven, this pending
      // goal will carry over into the next frame (at the BACK
      // of the list)
      bool failure = false;
      std::vector<std::pair<ASTNode, std::shared_ptr<Proof>>>
          arg_pfs;
      for (const auto &to_prove : pending_pf_of) {
        auto res = get_theorem_by_value(
            InferenceRule({}, {}, to_prove));

        if (!res.has_value()) {
          for (const auto &popped_thm : popped.theorems) {
            if (popped_thm.second.thm ==
                InferenceRule({}, {}, to_prove)) {
              res = popped_thm.second;
              break;
            }
          }
        }

        if (!res.has_value()) {
          failure = true;
          break;
        }
        const auto pf = res.value().pf;
        arg_pfs.push_back({res.value().thm.consequence, pf});
      }
      if (failure) {
        frames.back().pending_goals.push_back(p);
        continue;
      }

      auto cur_rule = r;
      for (const auto &pf : arg_pfs) {
        Subs subs;
        cur_rule = Theorem(
            cur_rule.thm.partial_apply(0, pf.first, subs)
                .value(),
            std::make_shared<Proof>(ApplicationStep(
                cur_rule, 0,
                Theorem(InferenceRule({}, {}, pf.first),
                        pf.second))));
      }
      popped.closed_goals.push_back(cur_rule);
    }

    for (const auto &g : popped.closed_goals) {
      const auto r =
          InferenceRule(popped.generics, frame_assumptions,
                        g.thm.consequence);
      add_theorem(
          Token(g.thm.consequence.text, fresh_with_prefix("t")),
          Theorem(r, std::make_shared<Proof>(
                         AbstractionStep(r, g.pf))));
    }
  } else {
    throw std::runtime_error("Attempted to pop global frame!");
  }
}

void InferenceMaker::abort_frame() {
  if (frames.size() > 1) {
    frames.pop_back();
  } else {
    throw std::runtime_error("Attempted to pop global frame!");
  }
}

void InferenceMaker::open_goal(const ASTNode &_goal) {
  for (const auto &g : get_current_goals()) {
    if (g == _goal) {
      return;
    }
  }
  frames.back().goals.push_front(_goal);
}

std::list<ASTNode> InferenceMaker::get_current_goals() const {
  return frames.back().goals;
}

void InferenceMaker::name_theorem(const InferenceRule &_thm,
                                  const Token &_name) {
  const auto res = get_theorem_by_value(_thm);
  if (!res.has_value()) {
    throw std::runtime_error("Failed to find proof of " +
                             _name.text);
  }
  add_theorem(_name, res.value());
}

void InferenceMaker::duplicate_theorem(
    const Token &_existing_name, const Token &_new_name) {
  // Find
  std::optional<Theorem> res;
  for (auto rit = frames.rbegin(); rit != frames.rend();
       ++rit) {
    for (const auto &p : rit->theorems) {
      if (p.first.text == _existing_name.text) {
        res = p.second;
        break;
      }
    }
  }

  if (!res.has_value()) {
    throw std::runtime_error("Failed to duplicate " +
                             _existing_name.text);
  }
  add_theorem(_new_name, res.value());
}

void InferenceMaker::rewrite(const Token &_rule_name,
                             const Token &_target,
                             const Token &_as) {
  const auto rule = get_theorem_by_name(_rule_name.text);
  const auto ante = get_theorem_by_name(_target.text);
  const auto res = rule.thm.rewrite(ante.thm.consequence);

  if (res.empty()) {
    throw std::runtime_error("No viable rewrites");
  }

  for (const auto &rr : res) {
    add_theorem(_as, Theorem(InferenceRule({}, {}, rr),
                             std::make_shared<Proof>(
                                 RewriteStep(rule, ante))));
  }
}

void InferenceMaker::partially_instantiate(
    const Token &_rule_name, const ASTNode &_fv_to_replace,
    const ASTNode &_replace_with, const Token &_as) {
  const auto rule = get_theorem_by_name(_rule_name.text);
  Subs subs;
  const auto res =
      rule.thm.replace(_fv_to_replace, _replace_with);
  add_theorem(
      _as,
      Theorem(res, std::make_shared<Proof>(InstantiationStep(
                       rule, _fv_to_replace, _replace_with))));
}

void InferenceMaker::partially_apply(const Token &_rule_name,
                                     const size_t &_arg_index,
                                     const Token &_arg_name,
                                     const Token &_as) {
  const auto rule = get_theorem_by_name(_rule_name.text);
  const auto arg = get_theorem_by_name(_arg_name.text);

  if (!arg.thm.requirements.empty() ||
      !arg.thm.free_variables.empty()) {
    throw std::runtime_error("Invalid partial application");
  }

  Subs subs;
  const auto res = rule.thm.partial_apply(
      _arg_index, arg.thm.consequence, subs);

  if (!res.has_value()) {
    throw std::runtime_error("Failed partial application");
  }

  add_theorem(_as,
              Theorem(res.value(),
                      std::make_shared<Proof>(ApplicationStep(
                          rule, _arg_index, arg))));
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
    _strm << " ";
  }

  _strm << "|- " << _thm.consequence;
  return _strm;
}

void print_pf(const Proof &_p, std::ostream &_strm) {
  if (std::holds_alternative<ApplicationStep>(_p)) {
    const auto v = std::get<ApplicationStep>(_p);
    _strm << "app " << v.r << " (pf: ";
    print_pf(*v.r.pf, _strm);
    _strm << ") on " << v.arg_index << " " << v.arg << " (pf: ";
    print_pf(*v.arg.pf, _strm);
    _strm << ")";
  } else if (std::holds_alternative<InstantiationStep>(_p)) {
    const auto v = std::get<InstantiationStep>(_p);
    _strm << "inst " << v.r << " (pf: ";
    print_pf(*v.r.pf, _strm);
    _strm << ") " << v.fv << " := " << v.replacement;
  } else if (std::holds_alternative<RewriteStep>(_p)) {
    const auto v = std::get<RewriteStep>(_p);
    _strm << "rw " << v.arg << "(pf: ";
    print_pf(*v.arg.pf, _strm);
    _strm << ") by " << v.r << "(pf: ";
    print_pf(*v.r.pf, _strm);
    _strm << ")";
  } else if (std::holds_alternative<AbstractionStep>(_p)) {
    const auto v = std::get<AbstractionStep>(_p);
    _strm << "abs " << v.r << " (pf: ";
    print_pf(*v.pf, _strm);
    _strm << ")";
  } else if (std::holds_alternative<Assumption>(_p)) {
    const auto v = std::get<Assumption>(_p);
    _strm << "assumption";
  } else if (std::holds_alternative<Axiom>(_p)) {
    const auto v = std::get<Axiom>(_p);
    _strm << "axiom";
  }

  else {
    throw std::runtime_error(
        "Internal error: Unexpected proof type when printing");
  }
}

std::ostream &operator<<(std::ostream &_strm,
                         const Theorem &_thm) {
  _strm << _thm.thm << " (pf: ";
  print_pf(*_thm.pf, _strm);
  _strm << ")";
  return _strm;
}
