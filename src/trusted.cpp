#include "trusted.hpp"

Subs freshen(const std::set<ASTNode> &_to_freshen,
             const ASTNode &_against) {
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

void check_proof(const InferenceRule &_thm,
                 const std::shared_ptr<Proof> &_pf,
                 const std::set<InferenceRule> &_assumptions) {
  const auto pf = *_pf;
  const auto thm = _thm;
  if (std::holds_alternative<ApplicationStep>(pf)) {
    const auto v = std::get<ApplicationStep>(pf);
    check_proof(v.r.thm, v.r.pf, _assumptions);
    check_proof(v.arg.thm, v.arg.pf, _assumptions);
    Subs subs;
    const auto arg = v.arg.thm;
    if (!arg.requirements.empty() ||
        !arg.free_variables.empty()) {
      throw std::runtime_error(
          "Malformed argument in application");
    }
    const auto res = v.r.thm.partial_apply(
        v.arg_index, arg.consequence, subs);
    if (!res.has_value()) {
      throw std::runtime_error(
          "Proof construction failure: Failed application");
    }
    if (res.value() != thm) {
      throw std::runtime_error(
          "Proof construction failure: Application result is "
          "incorrect");
    }
  } else if (std::holds_alternative<InstantiationStep>(pf)) {
    const auto v = std::get<InstantiationStep>(pf);
    check_proof(v.r.thm, v.r.pf, _assumptions);
    if (!v.r.thm.free_variables.contains(v.fv)) {
      throw std::runtime_error(
          "Proof construction failure: Invalid instantiation");
    }
    const auto res = v.r.thm.replace(v.fv, v.replacement);
    if (res != thm) {
      throw std::runtime_error(
          "Proof construction failure: Invalid instantiation");
    }
  } else if (std::holds_alternative<RewriteStep>(pf)) {
    const auto v = std::get<RewriteStep>(pf);
    check_proof(v.r.thm, v.r.pf, _assumptions);
    check_proof(v.arg.thm, v.arg.pf, _assumptions);
    const auto arg = v.arg.thm;
    if (!arg.requirements.empty() ||
        !arg.free_variables.empty()) {
      throw std::runtime_error(
          "Malformed argument in application");
    }
    const auto res = v.r.thm.rewrite(arg.consequence);
    if (!res.contains(thm.consequence)) {
      throw std::runtime_error(
          "Proof check failure: Invalid rewrite");
    }
  } else if (std::holds_alternative<Axiom>(pf)) {
    const auto v = std::get<Axiom>(pf);
    if (v.value != thm) {
      throw std::runtime_error(
          "Proof construction failure: Axiom mismatch");
    }
  } else if (std::holds_alternative<Assumption>(pf)) {
    const auto v = std::get<Assumption>(pf);
    if (v.value != thm) {
      throw std::runtime_error(
          "Proof construction failure: Assumption mismatch");
    } else if (!_assumptions.contains(v.value)) {
      throw std::runtime_error(
          "Proof construction failure: Illegal assumption");
    }
  } else if (std::holds_alternative<AbstractionStep>(pf)) {
    const auto v = std::get<AbstractionStep>(pf);
    auto assumptions = _assumptions;
    for (const auto &a : v.r.requirements) {
      assumptions.insert(
          InferenceRule(v.r.free_variables, {}, a));
    }
    check_proof(
        InferenceRule(v.r.free_variables, {}, v.r.consequence),
        v.pf, assumptions);
  } else {
    throw std::runtime_error(
        "Internal error: Unexpected proof type during theorem "
        "construction");
  }
}
