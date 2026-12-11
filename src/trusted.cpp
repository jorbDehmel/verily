#include "trusted.hpp"
#include <algorithm>
#include <cassert>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <vector>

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

bool InferenceRule::operator==(
    const InferenceRule &_other) const noexcept {
  return consequence == _other.consequence &&
         free_variables == _other.free_variables &&
         requirements == _other.requirements;
}

std::optional<ASTNode> InferenceRule::try_apply(
    const std::vector<ASTNode> &_premises) const noexcept {
  std::list<std::pair<ASTNode, ASTNode>> subs;
  return try_apply(_premises, subs);
}

InferenceRule InferenceRule::replace(
    const std::list<std::pair<ASTNode, ASTNode>> &_subs)
    const noexcept {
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
    const std::list<std::pair<ASTNode, ASTNode>> &_kv_pairs)
    const {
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
          ASTNode(Token("PROOF", _file, _line, _col),
                  {proof.has_value()
                       ? proof.value()
                       : ASTNode(Token("NULL", _file, _line,
                                       _col))}),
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
      fvs, given_block.children, deduce_block.children.front(),
      proof == ASTNode(Token(_from.text, "NULL"))
          ? std::optional<ASTNode>()
          : proof);
}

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

// TODO: Fix freshening!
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
  frames.back().theorems[name] = _thm;
  close_goal(_thm.consequence);
  if (debug) {
    std::cout << "Derived theorem " << _thm << "\n\n";
  }
  return _thm;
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
      throw std::runtime_error("Failed to resolve all free "
                               "variables in 'backward'");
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
  if (debug) {
    std::cerr << "Failed backward pattern match:\n"
              << "Expected: " << _goal << "\n"
              << "Observed: "
              << _rule.consequence.replace(substitutions)
              << "\nwith remaining free variables [";
    for (const auto &fv : free_variables) {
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

void InferenceMaker::push(
    const std::set<ASTNode> &_generics) noexcept {
  frames.push_back(Frame{.generics = _generics});
}

void InferenceMaker::pop() {
  if (frames.size() > 1) {
    const auto popped = frames.back();
    frames.pop_back();

    std::vector<ASTNode> frame_assumptions;
    for (const auto &thm : popped.theorems) {
      if (!thm.second.proof.has_value()) {
        if (!thm.second.requirements.empty()) {
          throw std::runtime_error(
              "Assumption has non-empty antecedent: How did "
              "you even do that?");
        }
        frame_assumptions.push_back(thm.second.consequence);
      }
    }
    if (!popped.goals.empty()) {
      std::cerr << "Unresolved goal(s) at end of frame: ";
      bool first = true;
      for (const auto &g : popped.goals) {
        if (first) {
          first = false;
        } else {
          std::cout << ", ";
        }
        std::cout << g;
      }
      std::cerr << '\n';
      throw std::runtime_error(
          "Unresolved goal(s) at end of frame");
    }

    for (const auto &goal : popped.closed_goals) {
      add_theorem(
          Token(goal.first.text, fresh_with_prefix("t")),
          Theorem(popped.generics, frame_assumptions,
                  goal.first, goal.second));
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
  if (!has(_goal)) {
    if (debug) {
      std::cout << "Adding goal " << _goal << '\n';
    }
    frames.back().goals.push_front(_goal);
  }
}

void InferenceMaker::close_goal(const ASTNode &_goal) {
  if (debug) {
    std::cout << "Dropping goal " << _goal << '\n';
  }
  std::erase_if(
      frames.back().goals, [&](const ASTNode &_item) -> bool {
        if (_item == _goal) {
          frames.back().closed_goals.push_back(
              {_item,
               get_theorem_by_value(_item).proof.value()});
          return true;
        }
        return false;
      });
}

std::list<ASTNode> InferenceMaker::get_current_goals() const {
  return frames.back().goals;
}
