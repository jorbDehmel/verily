#include "trusted.hpp"
#include <algorithm>
#include <cassert>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <variant>
#include <vector>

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

bool TokenStream::done() const noexcept {
  return pos >= data.size();
}

Token TokenStream::cur() const noexcept {
  if (pos >= data.size()) {
    return Token("EOF", "NULL", 0, 0);
  }
  return data.at(pos);
}

void TokenStream::append(
    const std::vector<Token> &_to_append) noexcept {
  for (const auto &tok : _to_append) {
    data.push_back(tok);
  }
}

void TokenStream::prepend(
    const std::vector<Token> &_to_prepend) noexcept {
  std::vector<Token> new_data;
  new_data.assign(_to_prepend.begin(), _to_prepend.end());
  for (size_t i = pos; i < data.size(); ++i) {
    new_data.push_back(data[i]);
  }
  pos = 0;
  data.assign(new_data.begin(), new_data.end());
}

void TokenStream::next() {
  ++pos;
}

Token TokenStream::cur_next() {
  const auto out = cur();
  next();
  return out;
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

bool ASTNode::operator<(const ASTNode &_other) const noexcept {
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

bool ASTNode::empty() const noexcept {
  return children.empty();
}

size_t ASTNode::size() const noexcept {
  return children.size();
}

ASTNode ASTNode::at(const size_t &_i) const {
  return children.at(_i);
}

bool ASTNode::operator==(
    const std::string &_other) const noexcept {
  return text.text == _other;
}

std::optional<ASTNode> InferenceRule::try_apply(
    const std::vector<ASTNode> &_premises) const noexcept {
  Subs subs;
  return try_apply(_premises, subs);
}

InferenceRule
InferenceRule::replace(const Subs &_subs) const noexcept {
  InferenceRule out = *this;
  for (const auto &p : _subs) {
    out = out.replace(p.first, p.second);
  }
  return out;
}

std::optional<InferenceRule> InferenceRule::partial_apply(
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

InferenceRule InferenceRule::partial_instantiate(
    const Subs &_kv_pairs) const {
  InferenceRule out = *this;
  for (const auto &p : _kv_pairs) {
    out = out.partial_instantiate(p.first, p.second);
  }
  return out;
}

ASTNode InferenceRule::to_ASTNode(
    const std::filesystem::path &_file, const uintmax_t &_line,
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
      });
}

ASTNode
InferenceRule::to_ASTNode(const Token &_pos) const noexcept {
  return to_ASTNode(_pos.file, _pos.line, _pos.col);
}

InferenceRule
InferenceRule::from_ASTNode(const ASTNode &_from) {
  assert(_from.size() == 4);
  const auto over_block = _from.at(0);
  const auto given_block = _from.at(1);
  const auto deduce_block = _from.at(2);
  assert(deduce_block.size() == 1);
  assert(over_block.text.text == "OVER");
  assert(given_block.text.text == "GIVEN");
  assert(deduce_block.text.text == "DEDUCE");
  std::set<ASTNode> fvs;
  for (const auto &fv : over_block.children) {
    fvs.insert(fv);
  }
  return InferenceRule(fvs, given_block.children,
                       deduce_block.children.front());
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
  return _strm;
}

// TODO: Fix freshening!
std::optional<InferenceRule> InferenceRule::partial_apply(
    const size_t &_position,
    const ASTNode &_value) const noexcept {
  InferenceRule out;

  Subs subs;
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
    return {};
  }

  for (size_t i = 0; i < requirements.size(); ++i) {
    if (i != _position) {
      out.requirements.push_back(
          requirements.at(i).replace(subs));
    }
  }
  out.consequence = consequence.replace(subs);
  return out;
}

// TODO: Fix freshening
std::optional<ASTNode>
InferenceRule::try_apply(const std::vector<ASTNode> &_premises,
                         Subs &_subs) const noexcept {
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

InferenceRule InferenceRule::partial_instantiate(
    const ASTNode &_generic_to_replace,
    const ASTNode &_value) const {
  if (!free_variables.contains(_generic_to_replace)) {
    throw std::runtime_error(
        "Invalid generic for partial instantiation");
  }

  InferenceRule out;
  Subs subs = {{_generic_to_replace, _value}};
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

  const auto freshening = freshen(free_variables, _upon);
  const auto fresh = replace(freshening);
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

  Subs subs;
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
  Subs subs;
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

InferenceMaker::Theorem InferenceMaker::get_theorem_by_name(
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

std::optional<InferenceMaker::Theorem>
InferenceMaker::get_theorem_by_value(
    const ASTNode &_thm) const noexcept {
  for (auto rit = frames.rbegin(); rit != frames.rend();
       ++rit) {
    for (const auto &p : rit->theorems) {
      if (p.second.thm.free_variables.empty() &&
          p.second.thm.requirements.empty() &&
          p.second.thm.consequence == _thm) {
        return p.second;
      }
    }
  }
  return {};
}

void InferenceMaker::add_assumption(
    const Token &_name, const ASTNode &_what) noexcept {
  return add_assumption(_name, InferenceRule({}, {}, _what));
}

void InferenceMaker::add_assumption(
    const Token &_name, const InferenceRule &_what) noexcept {
  const Token name = Token(_name, fix_name(_name.text, "h"));
  add_theorem(_name, Theorem(_what, std::make_shared<Proof>(
                                        Assumption(_what))));
  if (debug) {
    std::cout << "Added assumption: " << _what << "\n\n";
  }
}

const InferenceMaker::Theorem
InferenceMaker::add_theorem(const Token &_name,
                            const Theorem &_thm) {
  frames.back().theorems[_name] = _thm;

  // erase goal (if present)
  if (_thm.thm.requirements.empty() &&
      _thm.thm.free_variables.empty()) {
    std::erase_if(frames.back().goals,
                  [&](const ASTNode &entry) {
                    return entry == _thm.thm.consequence;
                  });
  }

  if (debug) {
    std::cout << "Derived theorem " << _thm << "\n\n";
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
      if (debug) {
        std::cout << "Remaining FVs:";
        for (const auto &fv : fvs) {
          std::cout << ' ' << fv;
        }
        std::cout << ", skipping " << _rule << " when WTS "
                  << _goal << "\n";
      }
      throw std::runtime_error("Failed to resolve all free "
                               "variables in 'backward'");
    }

    if (debug) {
      std::cout << "Trying rule: " << _rule << "\n";
    }

    std::vector<ASTNode> replaced_requirements;
    std::vector<ASTNode> partial_subproofs;
    for (const auto &to_prove_schema : rule.requirements) {
      const auto to_prove = to_prove_schema.replace(subs);
      replaced_requirements.push_back(to_prove);
      partial_subproofs.push_back(
          ASTNode(Token(_name, "THEOREM"),
                  {to_prove, Token(_name, "REPLACE_ME")}));
    }

    assert(replaced_requirements.size() ==
           rule.requirements.size());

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

  // Error!
  if (debug) {
    std::cerr << "Failed backward pattern match:\n"
              << "Expected: " << _goal << "\n"
              << "Observed: " << rule.consequence.replace(subs)
              << "\nwith remaining free variables [";
    for (const auto &fv : fvs) {
      std::cerr << ' ' << fv;
    }
    std::cerr << " ]\n";
  }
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
  if (_name == "NULL") {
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
    const auto popped = frames.back();
    frames.pop_back();

    std::vector<ASTNode> frame_assumptions;
    for (const auto &p : popped.theorems) {
      const auto name = p.first;
      const auto thm = p.second;
      if (std::holds_alternative<Assumption>(*thm.pf)) {
        if (!thm.thm.requirements.empty()) {
          throw std::runtime_error(
              "Assumption has non-empty antecedent: How did "
              "you even do that?");
        }
        frame_assumptions.push_back(thm.thm.consequence);
      }
    }

    for (const auto &g : popped.goals) {
      if (!get_theorem_by_value(g).has_value()) {
        std::cerr << "Unresolved goal at end of frame: " << g
                  << '\n';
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
        auto res = get_theorem_by_value(to_prove);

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
          std::cout << "Failed to prove " << goal
                    << " because we don't have proof of "
                    << to_prove << '\n';
          failure = true;
          break;
        }
        const auto pf = res.value().pf;
        arg_pfs.push_back({res.value().thm.consequence, pf});
      }
      if (failure) {
        std::cerr << "WARNING: Unfinished pending goal " << goal
                  << " at frame pop\n";
        frames.back().pending_goals.push_back(p);
        continue;
      }

      std::shared_ptr<Proof> pf_of_goal = r.pf;
      auto cur_rule = r.thm;
      for (const auto &pf : arg_pfs) {
        pf_of_goal = std::make_shared<Proof>(ApplicationStep(
            cur_rule, pf_of_goal, 0, pf.first, pf.second));
        cur_rule = cur_rule.partial_apply(0, pf.first).value();
      }

      add_theorem(
          Token(goal.text, fresh_with_prefix("t")),
          Theorem(InferenceRule(popped.generics,
                                frame_assumptions, goal),
                  pf_of_goal));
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
  if (debug) {
    std::cout << "Adding goal " << _goal << '\n';
  }
  frames.back().goals.push_front(_goal);
}

std::list<ASTNode> InferenceMaker::get_current_goals() const {
  return frames.back().goals;
}

void InferenceMaker::name_theorem(const ASTNode &_thm,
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
  bool did_something = false;
  const auto ante = get_theorem_by_name(_target.text);

  const auto res =
      rule.thm.rewrite(ante.thm.consequence, did_something);

  if (!did_something) {
    std::cerr << "Failed to rewrite " << ante.thm.consequence
              << " with rule " << _rule_name << ' ' << rule
              << '\n';
    throw std::runtime_error("Failed rewrite");
  }
  add_theorem(Token(_rule_name, fix_name(_as.text, "l")),
              Theorem(InferenceRule({}, {}, res),
                      std::make_shared<Proof>(RewriteStep(
                          rule.thm, rule.pf,
                          ante.thm.consequence, ante.pf))));
}

void InferenceMaker::partially_instantiate(
    const Token &_rule_name, const ASTNode &_fv_to_replace,
    const ASTNode &_replace_with, const Token &_as) {
  const auto rule = get_theorem_by_name(_rule_name.text);
  const auto res = rule.thm.partial_instantiate(_fv_to_replace,
                                                _replace_with);
  add_theorem(
      Token(_rule_name, fix_name(_as.text, "l")),
      InferenceMaker::Theorem(
          res, std::make_shared<Proof>(InstantiationStep(
                   rule.thm, rule.pf, _fv_to_replace,
                   _replace_with))));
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

  const auto res =
      rule.thm.partial_apply(_arg_index, arg.thm.consequence);

  if (!res.has_value()) {
    throw std::runtime_error("Failed partial application");
  }

  add_theorem(
      Token(_rule_name, fix_name(_as.text, "l")),
      InferenceMaker::Theorem(
          res.value(), std::make_shared<Proof>(ApplicationStep(
                           rule.thm, rule.pf, _arg_index,
                           arg.thm.consequence, arg.pf))));
}

std::ostream &operator<<(std::ostream &_strm,
                         const InferenceMaker::Theorem &_thm) {
  std::function<void(const Proof &_p)> print_pf =
      [&](const Proof &_p) {
        if (std::holds_alternative<ApplicationStep>(_p)) {
          const auto v = std::get<ApplicationStep>(_p);
          _strm << "app " << v.r << " (pf: ";
          print_pf(*v.r_pf);
          _strm << ") on " << v.arg_index << " " << v.arg
                << " (pf: ";
          print_pf(*v.arg_pf);
          _strm << ")";
        } else if (std::holds_alternative<InstantiationStep>(
                       _p)) {
          const auto v = std::get<InstantiationStep>(_p);
          _strm << "inst " << v.r << " (pf: ";
          print_pf(*v.r_pf);
          _strm << ") " << v.fv << " := " << v.replacement;
        } else if (std::holds_alternative<RewriteStep>(_p)) {
          const auto v = std::get<RewriteStep>(_p);
          _strm << "rw " << v.arg << "(pf: ";
          print_pf(*v.arg_pf);
          _strm << ") by " << v.r << "(pf: ";
          print_pf(*v.r_pf);
          _strm << ")";
        } else if (std::holds_alternative<Assumption>(_p)) {
          const auto v = std::get<Assumption>(_p);
          _strm << "assumption";
        }

        else {
          throw std::runtime_error(
              "Internal error: Unexpected proof type");
        }
      };

  _strm << _thm.thm << " (pf: ";
  print_pf(*_thm.pf);
  _strm << ")";
  return _strm;
}
