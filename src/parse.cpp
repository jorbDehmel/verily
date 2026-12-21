#include "parse.hpp"
#include "inference.hpp"
#include "trusted.hpp"
#include <cassert>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <sstream>
#include <stdexcept>

// If there are two in a row, they should be two separate tokens
const static std::set<char> singletons({'(', ')', '{', '}', '[',
                                        ']'});

// Encountering these from text (or vice versa) creates a new
// token
const static std::set<char> operator_chars({
    ';', ':', '\'', '.', ',', '^', '!', '`',
    '~', '@', '#',  '$', '%', '&', '*', '-',
    '+', '=', '\\', '|', '<', '>', '?', '/',
});

bool TokenStream::done() const noexcept {
  return pos >= data.size();
}

Token TokenStream::cur() const noexcept {
  if (pos >= data.size()) {
    return "EOF";
  }
  return data.at(pos);
}

Location TokenStream::loc() const noexcept {
  if (locs.empty()) {
    std::cerr << "No location data: How?\n";
    assert(false);
  }
  if (pos >= data.size()) {
    return locs.back();
  }
  return locs.at(pos);
}

void TokenStream::append(const TokenStream &_other) noexcept {
  for (const auto &tok : _other.data) {
    data.push_back(tok);
  }
  for (const auto &loc : _other.locs) {
    locs.push_back(loc);
  }
}

void TokenStream::prepend(const TokenStream &_other) noexcept {
  std::vector<Token> new_data;
  std::vector<Location> new_locs;
  new_data.assign(_other.data.begin(), _other.data.end());
  new_locs.assign(_other.locs.begin(), _other.locs.end());
  for (size_t i = pos; i < data.size(); ++i) {
    new_data.push_back(data[i]);
    new_locs.push_back(locs[i]);
  }
  pos = 0;
  data.assign(new_data.begin(), new_data.end());
  locs.assign(new_locs.begin(), new_locs.end());
}

void TokenStream::next() {
  ++pos;
}

Token TokenStream::cur_next() {
  const auto out = cur();
  next();
  return out;
}

Token TokenStream::expect(std::set<std::string> what) {
  const auto cur_tok = cur();
  if (!what.contains(cur_tok)) {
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

    throw std::runtime_error("Expected " + what_ss.str() +
                             ", but saw " + cur_tok);
  }
  next();
  return cur_tok;
}

/**
 * @brief Ignores the text of _t and attempts to apply _r using
 * adjacent arguments of _t. This is NOT recursive!
 */
std::vector<ASTNode> apply_parse(const InferenceRule &_rule,
                                 const std::vector<ASTNode> &_t,
                                 bool &_did_change) {
  const size_t w = _rule.requirements.size();
  std::vector<ASTNode> out;
  _did_change = false;

  // TODO: Move window other direction
  for (size_t i = 0; i < _t.size(); ++i) {
    std::optional<InferenceRule> r = _rule;
    for (size_t arg = 0;
         arg < w && r.has_value() && i + arg < _t.size();
         ++arg) {
      Subs subs;
      r = r.value().partial_apply(0, _t.at(i + arg), subs);
    }

    if (r.has_value() && r->requirements.empty()) {
      // Successful application
      _did_change = true;
      out.push_back(r.value().consequence);
      i += w - 1;
    } else {
      // No modification can be made
      out.push_back(_t.at(i));
    }
  }

  // std::cout << "Reduced to [";
  // for (const auto &t : out) {
  //   std::cout << ' ' << t;
  // }
  // std::cout << "]\n";

  return out;
}

TokenStream lex_text(const std::string &_text,
                     const std::filesystem::path &_fp) {
  std::vector<Token> out;
  std::vector<Location> locs;
  int line = 1;
  int col = 0;
  std::string cur;
  bool in_comment = false;
  bool in_string = false;
  bool in_operator = false;
  const auto add_tok = [&]() {
    if (!cur.empty()) {
      if (!in_comment) {
        out.push_back(cur);
        locs.push_back(Location(_fp, line, col));
      }
      cur.clear();
    }
  };
  for (const auto &c : _text) {
    if (c == '"') {
      cur.push_back(c);
      if (in_string) {
        add_tok();
      }
      in_string = !in_string;
    } else if (in_string) {
      cur.push_back(c);
    }

    else if (c == '#') {
      in_comment = true;
    } else if ((c == '/' && cur == "/") ||
               (c == '-' && cur == "-")) {
      cur.clear();
      in_comment = true;
    } else if (c == '\n') {
      add_tok();
      ++line;
      col = 0;
      in_comment = false;
    } else if (c == ' ' || c == '\t') {
      add_tok();
    }

    else if (singletons.contains(c)) {
      in_operator = false;
      add_tok();
      cur = c;
      add_tok();
    }

    else if (operator_chars.contains(c)) {
      if (!in_operator) {
        in_operator = true;
        add_tok();
      }
      cur += c;
    } else {
      if (in_operator) {
        in_operator = false;
        add_tok();
      }
      cur += c;
    }

    ++col;
    if (col > 65) {
      throw std::runtime_error("Lines should not exceed 64 "
                               "characters (offender: line " +
                               std::to_string(line) + ")");
    }
  }
  add_tok();
  return TokenStream(out, locs);
}

std::string load_file(const std::filesystem::path &_fp) {
  std::ifstream f(_fp);
  if (!f.is_open()) {
    throw std::runtime_error("Failed to open " + _fp.string());
  }
  std::string line, text;
  while (!f.eof()) {
    std::getline(f, line);
    text += line + "\n";
  }
  return text;
}

TokenStream lex_file(const std::filesystem::path &_fp) {
  return lex_text(load_file(_fp), _fp);
}

// Parses a single statement
ASTNode Parser::parse_statement() {
  const Token t = ts.cur_next();
  if (debug) {
    std::cout << "parse_statement at " << t << '\n';
  }
  if (t == ";") {
    return ASTNode("NULL");
  } else if (t == "ls") {
    return ASTNode("LS");
  } else if (t == "quit") {
    return ASTNode("QUIT");
  } else if (t == "help") {
    return ASTNode("HELP");
  } else if (t == "{") {
    ASTNode out("SCOPE");
    while (!ts.done() && ts.cur() != "}") {
      out.children.push_back(parse_statement());
    }
    ts.next();
    return out;
  } else if (t == "include" || t == "import") {
    const auto written = ts.cur_next();
    return ASTNode(Token("INCLUDE"),
                   {written.substr(1, written.size() - 2)});
  } else if (t == "setting" || t == "option" || t == "meta") {
    const auto written = ts.cur_next();
    return ASTNode("META",
                   {written.substr(1, written.size() - 2)});
  } else if (t == "notation") {
    std::string name = "NULL";
    if (ts.cur() != ":") {
      name = ts.cur();
      ts.next();
    }
    auto pos = ts.expect({":"});
    ASTNode over_block("OVER");
    if (ts.cur() == "over") {
      ts.next();
      while (!ts.done() && ts.cur() != "given" &&
             ts.cur() != "deduce") {
        over_block.children.push_back(parse_expr());
        while (ts.cur() == ",") {
          ts.next();
        }
      }
    }
    pos = ts.expect({"given"});
    const ASTNode given_block("GIVEN", parse_expr().children);
    pos = ts.expect({"deduce"});
    const ASTNode deduce_block("DEDUCE", {parse_expr()});

    ASTNode before("BEFORE");
    if (ts.cur() == "before") {
      ts.next();
      before.children.push_back(ts.cur_next());
    }
    const auto out =
        ASTNode("NOTATION", {name, over_block, given_block,
                             deduce_block, before});
    return out;
  } else if (t == "axiom") {
    std::string name = "NULL";
    if (ts.cur() != ":") {
      name = ts.cur();
      ts.next();
    }
    auto pos = ts.expect({":"});
    ASTNode over_block("OVER");
    if (ts.cur() == "over") {
      ts.next();
      while (!ts.done() && ts.cur() != "given" &&
             ts.cur() != "deduce") {
        over_block.children.push_back(parse_expr());
        while (ts.cur() == ",") {
          ts.next();
        }
      }
    }
    ASTNode given_block("GIVEN");
    if (ts.cur() == "given") {
      ts.next();
      while (!ts.done() && ts.cur() != "deduce") {
        given_block.children.push_back(parse_expr());
        while (ts.cur() == ",") {
          ts.next();
        }
      }
    }
    pos = ts.expect({"deduce"});
    ASTNode deduce_block("DEDUCE", {parse_expr()});
    return ASTNode("AXIOM", {over_block, given_block,
                             deduce_block, ASTNode(name)});
  } else if (t == "theorem") {
    std::string name = "NULL";
    if (ts.cur() != ":") {
      name = ts.cur();
      ts.next();
    }
    auto pos = ts.expect({":"});
    ASTNode over_block("OVER");
    if (ts.cur() == "over") {
      ts.next();
      while (!ts.done() && ts.cur() != "given" &&
             ts.cur() != "deduce") {
        over_block.children.push_back(parse_expr());
        while (ts.cur() == ",") {
          ts.next();
        }
      }
    }
    ASTNode given_block("GIVEN");
    if (ts.cur() == "given") {
      ts.next();
      while (!ts.done() && ts.cur() != "deduce") {
        given_block.children.push_back(parse_expr());
        while (ts.cur() == ",") {
          ts.next();
        }
      }
    }
    pos = ts.expect({"deduce"});
    const ASTNode deduce_block("DEDUCE", {parse_expr()});
    pos = ts.expect({"by"});
    const auto proof = parse_statement();
    return ASTNode("THEOREM",
                   {over_block, given_block, deduce_block,
                    proof, ASTNode(name)});
  } else if (t == "sandbox") {
    auto pos = ts.expect({":"});
    ASTNode over_block("OVER");
    if (ts.cur() == "over") {
      ts.next();
      while (!ts.done() && ts.cur() != "given" &&
             ts.cur() != "deduce") {
        over_block.children.push_back(parse_expr());
        while (ts.cur() == ",") {
          ts.next();
        }
      }
    }
    ASTNode given_block("GIVEN");
    if (ts.cur() == "given") {
      ts.next();
      while (!ts.done() && ts.cur() != "deduce") {
        given_block.children.push_back(parse_expr());
        while (ts.cur() == ",") {
          ts.next();
        }
      }
    }
    pos = ts.expect({"by"});
    const auto proof = parse_statement();
    return ASTNode("SANDBOX", {over_block, given_block, proof});
  }

  // Proof stuff

  else if (ts.cur() == "}") {
    return ASTNode("END_PROOF");
  }

  else if (t == "forward" || t == "fw") {
    const auto name = ts.cur_next();
    ASTNode on("ON");
    ASTNode as("NULL");
    if (ts.cur() == "on") {
      ts.next();
      do {
        while (!ts.done() && ts.cur() == ",") {
          ts.next();
        }
        on.children.push_back(ts.cur_next());
      } while (!ts.done() && ts.cur() == ",");
    }
    if (ts.cur() == "as") {
      ts.expect({"as"});
      as.text = ts.cur_next();
    }
    if (ts.cur() == "at") {
      ts.expect({"at"});
      as.children.push_back(ts.cur_next());
      on.children.push_back(as.children.front());
    }
    return ASTNode("FORWARD", {name, on, as});
  } else if (t == "sweep") {
    const auto n = ts.cur_next();
    return ASTNode("SWEEP", {n});
  } else if (t == "rewrite" || t == "rw") {
    const auto name = ts.cur_next();
    ASTNode on("ON");
    ASTNode as("NULL");
    const auto choice = ts.expect({"on", "at"});
    on.children.push_back(ts.cur_next());
    if (choice == "on") {
      if (ts.cur() == "as") {
        ts.expect({"as"});
        as.text = ts.cur_next();
      }
    } else {
      as.children.push_back(on.children.front());
    }
    return ASTNode("REWRITE", {name, on, as});
  } else if (t == "backward" || t == "bw") {
    const auto name = ts.cur_next();
    return ASTNode("BACKWARD", {name});
  } else if (t == "wts") {
    const auto goal = parse_expr();
    ts.expect({"{"});
    return ASTNode("WTS", {goal});
  } else if (t == "theorem" || t == "lemma") {
    std::string name = "NULL";
    if (ts.cur() != ":") {
      name = ts.cur();
      ts.next();
    }
    auto pos = ts.expect({":"});
    ASTNode over_block("OVER");
    if (ts.cur() == "over") {
      ts.next();
      while (!ts.done() && ts.cur() != "given" &&
             ts.cur() != "deduce") {
        over_block.children.push_back(parse_expr());
        while (ts.cur() == ",") {
          ts.next();
        }
      }
    }
    ASTNode given_block("GIVEN");
    if (ts.cur() == "given") {
      ts.next();
      while (!ts.done() && ts.cur() != "deduce") {
        given_block.children.push_back(parse_expr());
        while (ts.cur() == ",") {
          ts.next();
        }
      }
    }
    pos = ts.expect({"deduce"});
    const ASTNode deduce_block("DEDUCE", {parse_expr()});
    pos = ts.expect({"by"});
    ts.expect({"{"});
    return ASTNode("THEOREM", {over_block, given_block,
                               deduce_block, ASTNode(name)});
  } else if (t == "have") {
    const auto thm = parse_expr();
    ts.expect({"as"});
    const auto name = ts.cur_next();
    return ASTNode("HAVE", {name, thm});
  } else if (t == "use") {
    // use ... as ... on ... as ...
    ASTNode vk_pairs("_");
    while (!ts.done() && ts.cur() != "on") {
      if (ts.cur() == ",") {
        ts.next();
      }
      const auto value = parse_expr();
      ts.expect({"as"});
      const auto key = parse_expr();
    }
    ts.expect({"on"});
    const auto rule_name = ts.cur_next();
    ASTNode as("NULL");
    if (ts.cur() == "as") {
      ts.expect({"as"});
      as.text = ts.cur_next();
    }
    return ASTNode("USE", {vk_pairs, rule_name, as});
  }

  else if (t == "ls") {
    return ASTNode("LS");
  }

  else if (t == "sorry") {
    return ASTNode("SORRY");
  }

  else if (t == "hint") {
    return ASTNode("HINT");
  }

  else if (t == ";") {
    return ASTNode("NULL");
  }

  return ASTNode(t);
}

Location Parser::loc() const noexcept {
  return ts.loc();
}

ASTNode Parser::parse_expr() {
  if (debug) {
    std::cout << "parse_expr at " << ts.cur() << '\n';
  }

  std::list<ASTNode> items;
  try {
    while (!ts.done() &&
           !expression_terminators.contains(ts.cur())) {
      if (ts.cur() == ")") {
        break;
      }

      const auto cur = ts.cur_next();

      if (cur == "(") {
        std::list<ASTNode> l;
        while (!ts.done() && ts.cur() != ")") {
          l.push_back(parse_expr());
        }
        ts.expect({")"});
        items.push_back(parse_expr_from_list(l));
      }

      // Non-parentheses case
      else {
        items.push_back(cur);
      }
    }
    if (ts.done()) {
      throw std::runtime_error("EOF during expression");
    }

    return parse_expr_from_list(items);
  } catch (std::runtime_error &e) {
    std::stringstream err_msg;
    err_msg << "In [";
    bool first = true;
    for (const auto &item : items) {
      if (first) {
        first = false;
      } else {
        err_msg << ' ';
      }
      err_msg << item;
    }
    err_msg << "]:\n" << e.what();
    throw std::runtime_error(err_msg.str());
  }
}

ASTNode Parser::parse_expr_from_list(
    const std::list<ASTNode> &_input_items) {
  if (_input_items.empty()) {
    throw std::runtime_error(
        "Cannot parse expression from empty list!");
  }
  const auto pos = _input_items.front().text;

  std::vector<ASTNode> items;
  items.assign(_input_items.begin(), _input_items.end());

  if (debug) {
    std::cout << __FILE__ << ":" << __LINE__ << ":"
              << __FUNCTION__ << ">";
    for (const auto &i : items) {
      std::cout << ' ' << i;
    }
    std::cout << "\n\n";
  }

  for (auto rit = order_of_operations.begin();
       rit != order_of_operations.end(); ++rit) {
    const auto name = rit->first;
    const auto rule = rit->second;
    bool did_change = true;
    while (did_change) {
      did_change = false;
      const auto next = apply_parse(rule, items, did_change);
      if (did_change) {
        items = next;
      }
    }

    if (debug) {
      std::cout << "After " << name << ": [";
      for (const auto &item : items) {
        std::cout << item << ' ';
      }
      std::cout << "]\n";
    }
  }

  if (items.size() != 1) {
    ASTNode out("_");
    out.children.assign(items.begin(), items.end());
    return out;
  }
  return items.front();
}
