#include "inference.hpp"
#include "trusted.hpp"
#include <functional>
#include <sstream>
#include <stdexcept>

Theorem InferenceMaker::get_theorem_by_name(
    const std::string &_name) const {
  for (auto rit = frames.rbegin(); rit != frames.rend();
       ++rit) {
    for (const auto &p : rit->theorems) {
      if (p.first == _name) {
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
  const Token name = fix_name(_name, "t");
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
        if (entry.first == _name) {
          return true;
        }
      }
    }
    return false;
  };

  if (!name_is_used(_prefix)) {
    return _prefix;
  }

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
    const Token &_name,
    const std::set<ASTNode> &_generics) noexcept {
  frames.push_back(Frame{.name = _name, .generics = _generics});
}

void InferenceMaker::pop() {
  if (frames.size() > 1) {
    auto popped = frames.back();
    frames.pop_back();

    // Abort!
    if (popped.name == "NULL") {
      return;
    }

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
        std::stringstream gs;
        gs << g;
        throw std::runtime_error(
            "Unresolved goal(s) at end of frame: " + gs.str());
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
                Theorem(InferenceRule(popped.generics, {},
                                      pf.first),
                        pf.second))));
      }
      popped.closed_goals.push_back(cur_rule);
    }

    for (const auto &g : popped.closed_goals) {
      const auto r =
          InferenceRule(popped.generics, frame_assumptions,
                        g.thm.consequence);
      add_theorem(fresh_with_prefix(popped.name),
                  Theorem(r, std::make_shared<Proof>(
                                 AbstractionStep(r, g.pf))));
    }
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
                             _name);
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
      if (p.first == _existing_name) {
        res = p.second;
        break;
      }
    }
  }

  if (!res.has_value()) {
    throw std::runtime_error("Failed to duplicate " +
                             _existing_name);
  }
  add_theorem(_new_name, res.value());
}

void InferenceMaker::rewrite(const Token &_rule_name,
                             const Token &_target,
                             const Token &_as) {
  const auto rule = get_theorem_by_name(_rule_name);
  const auto ante = get_theorem_by_name(_target);
  const auto res = rule.thm.rewrite(ante.thm.consequence);

  if (res.empty()) {
    throw std::runtime_error("No viable rewrites");
  }

  for (const auto &rr : res) {
    add_theorem(fresh_with_prefix(_as),
                Theorem(InferenceRule({}, {}, rr),
                        std::make_shared<Proof>(
                            RewriteStep(rule, ante))));
  }
}

void InferenceMaker::partially_instantiate(
    const Token &_rule_name, const ASTNode &_fv_to_replace,
    const ASTNode &_replace_with, const Token &_as) {
  const auto rule = get_theorem_by_name(_rule_name);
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
  const auto rule = get_theorem_by_name(_rule_name);
  const auto arg = get_theorem_by_name(_arg_name);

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
    _strm << _node.text;
  } else {
    _strm << "(" << _node.text;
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
    _strm << "{";
    bool first = true;
    for (const auto &fv : _thm.free_variables) {
      if (first) {
        first = false;
      } else {
        _strm << ", ";
      }
      _strm << fv;
    }
    _strm << "} ";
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
    _strm << "assumption " << v.value;
  } else if (std::holds_alternative<Axiom>(_p)) {
    const auto v = std::get<Axiom>(_p);
    _strm << "axiom " << v.value;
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

void rule_to_json(const InferenceRule &_r,
                  std::ostream &_into) {
  _into << "{\"free_variables\": [";
  bool first = true;
  for (const auto &fv : _r.free_variables) {
    if (first) {
      first = false;
    } else {
      _into << ", ";
    }
    _into << "\"" << fv << "\"";
  }
  _into << "], \"requirements\": [";
  first = true;
  for (const auto &req : _r.requirements) {
    if (first) {
      first = false;
    } else {
      _into << ", ";
    }
    _into << "\"" << req << "\"";
  }
  _into << "], \"consequent\": \"" << _r.consequence << "\"}";
}

void pf_to_json(const Proof &_p, std::ostream &_into) {
  if (std::holds_alternative<ApplicationStep>(_p)) {
    const auto v = std::get<ApplicationStep>(_p);
    _into << "{\"type\": \"application\", \"rule\": ";
    rule_to_json(v.r.thm, _into);
    _into << ", \"rule_proof\": ";
    pf_to_json(*v.r.pf, _into);
    _into << ", \"arg_index\": " << v.arg_index
          << ", \"arg\": ";
    rule_to_json(v.arg.thm, _into);
    _into << ", \"arg_proof\": ";
    pf_to_json(*v.arg.pf, _into);
    _into << "}";
  } else if (std::holds_alternative<InstantiationStep>(_p)) {
    const auto v = std::get<InstantiationStep>(_p);
    _into << "{\"type\": \"instantiation\", \"rule\": ";
    rule_to_json(v.r.thm, _into);
    _into << ", \"rule_proof\": ";
    pf_to_json(*v.r.pf, _into);
    _into << ", \"to_replace\": " << v.fv
          << ", \"replacement\": \"" << v.replacement << "\"}";
  } else if (std::holds_alternative<RewriteStep>(_p)) {
    const auto v = std::get<RewriteStep>(_p);
    _into << "{\"type\": \"rewrite\", \"on\": ";
    rule_to_json(v.arg.thm, _into);
    _into << ", \"on_proof\": ";
    pf_to_json(*v.arg.pf, _into);
    _into << ", \"rule\": ";
    rule_to_json(v.r.thm, _into);
    _into << ", \"rule_proof\": ";
    pf_to_json(*v.r.pf, _into);
    _into << "}";
  } else if (std::holds_alternative<AbstractionStep>(_p)) {
    const auto v = std::get<AbstractionStep>(_p);
    _into << "{\"type\": \"abstraction\", \"rule\": ";
    rule_to_json(v.r, _into);
    _into << ", \"proof\": ";
    pf_to_json(*v.pf, _into);
    _into << "}";
  } else if (std::holds_alternative<Assumption>(_p)) {
    const auto v = std::get<Assumption>(_p);
    _into << "{\"type\": \"assumption\", \"value\": ";
    rule_to_json(v.value, _into);
    _into << "}";
  } else if (std::holds_alternative<Axiom>(_p)) {
    const auto v = std::get<Axiom>(_p);
    _into << "{\"type\": \"axiom\", \"value\": ";
    rule_to_json(v.value, _into);
    _into << "}";
  } else {
    throw std::runtime_error("Internal error: Unexpected proof "
                             "type when printing JSON");
  }
}

void pf_to_json(std::ostream &_into, const Theorem &_thm) {
  _into << "{" << "\"theorem\": ";
  rule_to_json(_thm.thm, _into);
  _into << ", \"proof\": ";
  pf_to_json(*_thm.pf, _into);
  _into << "}";
}

void pf_to_latex_fitch(std::ostream &_into,
                       const Theorem &_thm) {
  size_t ind = 0;
  _into << "\\documentclass{article}\n"
        << "\\usepackage{fitch}\n"
        << "\\begin{document}\n";
  _into << "\\[\n\\begin{nd}\n";
  std::function<size_t(const Theorem &)> f =
      [&](const Theorem &_t) {
        const auto cur_ind = ind++;
        const auto thm = _t.thm;
        const auto pf = *_t.pf;
        switch (pf.index()) {
        case 0: { // ApplicationStep
          const auto v = std::get<0>(pf);
          const auto f_ind = f(v.r);
          const auto x_ind = f(v.arg);
          _into << "\\have {" << cur_ind << "} {\\texttt{"
                << thm << "}} \\by{Using \\ndref{" << x_ind
                << "} as arg " << v.arg_index << " of \\ndref{"
                << f_ind << "}}{}\n";
        } break;
        case 1: { // InstantiationStep
          const auto v = std::get<1>(pf);
          const auto before_ind = f(v.r);
          _into << "\\have {" << cur_ind << "} {\\texttt{"
                << thm << "}} \\by{\\ndref{" << before_ind
                << "}[" << v.fv << " := " << v.replacement
                << "]}{}\n";
        } break;
        case 2: { // RewriteStep
          const auto v = std::get<2>(pf);
          const auto f_ind = f(v.r);
          const auto x_ind = f(v.arg);
          _into << "\\have {" << cur_ind << "} {\\texttt{"
                << thm << "}} \\by{Using \\ndref{" << f_ind
                << "} to rewrite \\ndref{" << x_ind << "}}{}\n";
        } break;
        case 3: { // Assumption
          const auto v = std::get<3>(pf);
          _into << "\\have {" << cur_ind << "} {\\texttt{"
                << v.value << "}} \\by{Assumption}{}\n";
        } break;
        case 4: { // AbstractionStep
          const auto v = std::get<4>(pf);
          _into << "\\open\n";
          for (const auto &hyp : v.r.requirements) {
            _into << "\\hypo {" << ind++ << "} {\\texttt{"
                  << hyp << "}}\n";
          }
          f(Theorem(v.r, v.pf));
          _into << "\\close\n";
          _into << "\\have {" << cur_ind << "} {\\texttt{"
                << v.r << "}} \\by{Abstraction}{}\n";
        } break;
        case 5: { // Axiom
          const auto v = std::get<5>(pf);
          _into << "\\have {" << cur_ind << "} {\\texttt{"
                << v.value << "}} \\by{Axiom}{}\n";
        } break;
        default:
          throw std::runtime_error("Unknown variant!");
          break;
        }
        return cur_ind;
      };
  f(_thm);
  _into << "\\end{nd}\n\\]\n"
        << "\\end{document}\n";
}
