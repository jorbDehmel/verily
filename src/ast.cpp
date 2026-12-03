/**
 * @brief Abstract syntax trees, tokens, and token streams. This
 * is MIT-licensed copyware. Jordan Dehmel, 2026.
 */

#include "ast.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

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
    std::cerr << "Argument " << _value
              << " failed to be of proper form for position "
              << _position << " of rule " << *this << '\n';
    std::cerr << "With existing substitutions:\n";
    for (const auto &sub : subs) {
      std::cerr << " - " << sub.first << " |-> " << sub.second
                << '\n';
    }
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

  std::vector<ASTNode> inputs;
  for (size_t i = 0; i < requirements.size(); ++i) {
    auto cur = pos;
    cur.back() += i;
    const auto at_cur = _upon.get(cur);
    if (!at_cur.has_value()) {
      throw std::runtime_error("Malformed rewrite position");
    }
    inputs.push_back(at_cur.value());
  }

  std::list<std::pair<ASTNode, ASTNode>> subs;
  const auto application_res = fresh.try_apply(inputs, subs);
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
  const size_t width = requirements.size();

  if (width == 1) {
    const auto application_res = try_apply({_t}, subs);
    if (application_res.has_value()) {
      out.push_back(_cur_pos);
    }
    for (size_t i = 0; i + width <= _t.size(); ++i) {
      auto new_pos = _cur_pos;
      new_pos.push_back(i);
      get_rewrite_locations(_t.at(i), new_pos);
    }
  } else {
    for (size_t i = 0; i + width <= _t.size(); ++i) {
      std::vector<ASTNode> items;
      for (size_t j = i; j < i + width; ++j) {
        items.push_back(_t.at(j));
      }

      if (try_apply(items).has_value()) {
      }

      auto new_pos = _cur_pos;
      new_pos.push_back(i);
      get_rewrite_locations(_t.at(i), new_pos);
    }
  }
}
