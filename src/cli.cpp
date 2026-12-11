#include "cli.hpp"
#include "parse.hpp"
#include "trusted.hpp"
#include <cassert>
#include <filesystem>
#include <functional>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <vector>

void Verily::json(std::ostream &_strm) const {
  const std::function<void(const ASTNode &)> print_ast_json =
      [&](const ASTNode &_what) -> void {
    const auto t = _what.text;
    if (t.text == "_") {
      _strm << "[";
      bool first = true;
      for (const auto &child : _what.children) {
        if (first) {
          first = false;
        } else {
          _strm << ", ";
        }
        print_ast_json(child);
      }
      _strm << "]";
    } else if (_what.children.empty()) {
      _strm << "\"" << t.text << "\"";
    } else {
      _strm << "[\"" << t.text << "\"";
      for (const auto &child : _what.children) {
        _strm << ", ";
        print_ast_json(child);
      }
      _strm << "]";
    }
  };
  _strm << "{\n"
           "  \"rules\": [\n"
           "    ";
  size_t rule_index = 0;
  bool first_rule = true;
  for (const auto &p : im.get_all_facts()) {
    const auto rule_name = p.first;
    const auto rule = p.second;
    if (first_rule) {
      first_rule = false;
    } else {
      _strm << ",\n"
               "    ";
    }
    ++rule_index;
    _strm << "{\n"
             "      \"name\": \""
          << rule_name
          << "\",\n"
             "      \"generics\": [\n"
             "        ";
    bool first = true;
    for (const auto &fv : rule.free_variables) {
      if (first) {
        first = false;
      } else {
        _strm << ",\n"
                 "        ";
      }
      print_ast_json(fv);
    }
    _strm << "\n"
             "      ],\n"
             "      \"premises\": [\n";
    first = true;
    for (const auto &premise : rule.requirements) {
      if (first) {
        first = false;
        _strm << "        ";
      } else {
        _strm << ",\n"
                 "        ";
      }
      print_ast_json(premise);
    }
    _strm << "\n"
             "      ],\n"
             "      \"consequence\": ";
    print_ast_json(rule.consequence);
    _strm << "\n"
             "    }";
  }
  _strm << "\n"
           "  ]\n"
           "}\n";
}

void Verily::process_statement(
    const ASTNode &_stmt,
    const std::filesystem::path &_cur_path) {
  if (debug) {
    std::cout << "On stmt " << _stmt << "\n";
  }

  if (_stmt.text.text == "AXIOM") {
    const auto over = _stmt.children.at(0);
    const auto given = _stmt.children.at(1);
    const auto consequence =
        _stmt.children.at(2).children.front();
    const auto name = _stmt.children.at(3).text;

    std::set<ASTNode> free_variables;
    std::vector<ASTNode> requirements;
    for (const auto &child : over.children) {
      free_variables.insert(child);
    }
    for (const auto &child : given.children) {
      requirements.push_back(child);
    }
    InferenceRule ir(free_variables, requirements, consequence);
    im.add_theorem(name, ir);
  }

  else if (_stmt.text.text == "THEOREM") {
    const auto over = _stmt.at(0);
    const auto given = _stmt.at(1);
    const auto deduce = _stmt.at(2);
    const auto proof = _stmt.at(3);
    const auto name = _stmt.at(4).text;
    const auto real_name =
        name.text == ""
            ? Token(deduce.text, im.fresh_with_prefix("t"))
            : name;

    std::set<ASTNode> fvs;
    for (const auto &v : over.children) {
      fvs.insert(v);
    }
    im.push(fvs);
    for (const auto &assumption : given.children) {
      im.add_assumption(
          Token(real_name, im.fresh_with_prefix("h")),
          assumption);
    }
    const auto res =
        process_proof(deduce.at(0), proof, real_name);
    // This adds the theorem
    im.pop();
  }

  // Theorems w/o goals or names
  else if (_stmt.text.text == "SANDBOX") {
    const auto over = _stmt.at(0);
    const auto given = _stmt.at(1);
    const auto proof = _stmt.at(2);
    std::set<ASTNode> fvs;
    for (const auto &v : over.children) {
      fvs.insert(v);
    }
    im.push(fvs);
    for (const auto &assumption : given.children) {
      im.add_assumption(
          Token(_stmt.text, im.fresh_with_prefix("h")),
          assumption);
    }
    const auto res =
        process_proof(ASTNode(Token(_stmt.text, "NULL")), proof,
                      Token(_stmt.text, "sandbox"));
    // Don't store the results
    im.abort_frame();
  }

  else if (_stmt.text.text == "NULL") {
    return;
  }

  else if (_stmt.text.text == "SCOPE") {
    im.push();
    for (const auto &stmt : _stmt.children) {
      process_statement(stmt, _cur_path);
    }
    im.pop();
  }

  else if (_stmt.text.text == "LS") {
    ls();
  }

  // Inclusion
  else if (_stmt.text.text == "INCLUDE") {
    // (INCLUDE path)
    const auto written = _stmt.children.front().text.text;
    do_file(written);
  }

  else if (_stmt.text.text == "META") {
    meta_handler(*this, _stmt);
  }

  else if (_stmt.text.text == "NOTATION") {
    const auto name = _stmt.at(0).text.text;
    const auto fvs = _stmt.at(1);
    const auto input_pattern = _stmt.at(2);
    const auto raw_output_pattern = _stmt.at(3).at(0);
    const auto before = _stmt.at(4);

    assert(raw_output_pattern.text.text == "_");
    assert(raw_output_pattern.at(0).empty());
    ASTNode output_pattern(raw_output_pattern.at(0).text);
    for (size_t i = 1; i < raw_output_pattern.size(); ++i) {
      output_pattern.children.push_back(
          raw_output_pattern.at(i));
    }

    std::set<ASTNode> real_fvs;
    for (const auto &fv : fvs.children) {
      real_fvs.insert(fv);
    }
    InferenceRule info(real_fvs, input_pattern.children,
                       output_pattern);

    // Find where to put it
    auto pos = parser.order_of_operations.end();

    if (!before.empty()) {
      const auto b = before.at(0).text.text;
      pos = parser.order_of_operations.begin();
      while (pos != parser.order_of_operations.end() &&
             pos->first != b) {
        ++pos;
      }
    }

    // Insert it
    parser.order_of_operations.insert(
        pos, std::make_pair(name, info));
  }

  else {
    std::cerr << "WARNING: Skipping unknown statement " << _stmt
              << "\n";
  }
}

void Verily::do_file(const std::filesystem::path &_fp) {
  std::filesystem::path actual_fp;
  try {
    actual_fp = package_manager.find(_fp, parser.ts.cur().file);
  } catch (std::runtime_error &) {
    throw std::runtime_error("Failed to find file '" +
                             _fp.string() + "'");
  }

  if (debug) {
    std::cout << "Requested filepath " << _fp << " resolved to "
              << actual_fp << '\n';
  }
  if (visited_files.contains(actual_fp)) {
    return;
  }
  visited_files.insert(actual_fp);
  const auto ts = lex_file(actual_fp);
  if (debug) {
    std::cout << "Prepending file ts:";
    for (const auto &tok : ts.data) {
      std::cout << ' ' << tok.text;
    }
    std::cout << '\n';
  }

  const auto n_toks_remaining =
      parser.ts.data.size() - parser.ts.pos;

  parser.ts.prepend(ts.data);
  while (!parser.ts.done() &&
         (parser.ts.data.size() - parser.ts.pos) >
             n_toks_remaining) {
    parse_and_process(actual_fp);
  }

  if (debug) {
    std::cout << "Finished file " << actual_fp << "\n";
  }
}

void Verily::ls() const noexcept {
  if (!parser.order_of_operations.empty()) {
    std::cout << "All " << parser.order_of_operations.size()
              << " active notations:\n";
    for (const auto &p : parser.order_of_operations) {
      std::cout << "  " << p.first << ": " << p.second << '\n';
    }
  }

  const auto theorems = im.get_all_facts();

  size_t n_axioms = 0;
  std::cout << "\nAll " << theorems.size() << " theorems:\n";
  for (const auto &p : theorems) {
    if (!p.second.proof.has_value()) {
      ++n_axioms;
    }

    std::cout << " " << p.first << ": " << p.second << '\n';
  }
  std::cout << "Total axioms: " << n_axioms << '\n';
}

std::optional<InferenceMaker::Theorem>
Verily::process_proof(const ASTNode &_goal,
                      const ASTNode &_proof,
                      const Token &_name) {
  if (debug) {
    std::cout << "Checking if " << _proof << " proves " << _goal
              << '\n';
  }

  im.open_goal(_goal);
  if (_proof.text.text != "PROOF") {
    throw std::runtime_error(
        "Cannot construct proof from block with label '" +
        _proof.text.text + "'!");
  }

  // Check proof
  for (const auto &pf : _proof.children) {
    if (im.get_current_goals().empty() &&
        pf.text.text != "LS") {
      std::cerr << "WARNING: No goals remain! Ignoring " << pf
                << "\n";
      continue;
    }

    const auto p = pf.text.text;
    if (p == "FORWARD") {
      const auto rule_name = pf.at(0).text;
      const auto on = pf.at(1);
      const auto as = pf.at(2);
      const auto rule = im.get_theorem_by_name(rule_name.text);
      std::list<std::pair<size_t, ASTNode>> args;
      std::vector<ASTNode> antecedent_pfs;
      size_t i = 0;
      for (const auto &arg : on.children) {
        if (arg != ASTNode(Token("_", "", 0, 0))) {
          const auto thm =
              im.get_theorem_by_name(arg.text.text);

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
      im.add_theorem(
          Token(rule_name, as.empty()
                               ? im.fresh_with_prefix("l")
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
          const std::list<
              std::pair<Token, InferenceMaker::Theorem>> &,
          const Token &, const std::vector<ASTNode> &)>
          apply_all =
              [&](const InferenceRule &_r,
                  const std::list<
                      std::pair<Token, InferenceMaker::Theorem>>
                      _facts,
                  const Token &_rule_name,
                  const std::vector<ASTNode> &_antecedents)
          -> bool {
        if (_r.requirements.empty()) {
          const auto thm = _r.consequence;
          if (im.has(thm)) {
            return false;
          }
          im.add_theorem(
              Token(_rule_name, im.fresh_with_prefix("s")),
              InferenceMaker::Theorem(
                  {}, {}, thm,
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
        const auto facts = im.get_all_facts();
        for (const auto &rule : facts) {
          // Apply to all combinations of facts
          progress |=
              apply_all(rule.second, facts, rule.first, {});
        }

        // Note: Sweep never changes the goal
        if (im.has(_goal)) {
          std::cout << "WARNING: Halting sweep after "
                    << cur_round << '\n';
          break;
        }
      }
    } else if (p == "REWRITE") {
      const auto rule_name = pf.at(0).text;
      const auto on = pf.at(1).at(0).text.text;
      const auto as = pf.at(2);
      const auto rule = im.get_theorem_by_name(rule_name.text);
      bool did_something = false;
      const auto ante = im.get_theorem_by_name(on);
      const auto res =
          rule.rewrite(ante.consequence, did_something);
      if (!did_something) {
        std::cerr << "Failed to rewrite " << ante.consequence
                  << " with rule " << rule_name << ' ' << rule
                  << '\n';
        throw std::runtime_error("Failed rewrite");
      }
      const InferenceMaker::Theorem t({}, {}, res, pf);
      im.add_theorem(
          Token(rule_name, as.empty()
                               ? im.fresh_with_prefix("l")
                               : as.at(0).text.text),
          t);
    } else if (p == "BACKWARD") {
      const auto rule_name = pf.at(0).text;
      const auto rule = im.get_theorem_by_name(rule_name.text);
      const auto cur_goal = im.get_current_goals().front();
      im.backward_apply(rule_name, rule, cur_goal);
    } else if (p == "WTS") {
      const auto goal = pf.at(0);
      const auto proof = pf.at(1);
      process_proof(
          goal, proof,
          Token(goal.text, im.fresh_with_prefix("wts")));
    } else if (p == "THEOREM") {
      const auto over = pf.at(0);
      const auto given = pf.at(1);
      const auto deduce = pf.at(2);
      const auto proof = pf.at(3);
      const auto name = pf.at(4).text;
      const auto real_name =
          name.text == ""
              ? Token(deduce.text, im.fresh_with_prefix("t"))
              : name;
      std::set<ASTNode> fvs;
      for (const auto &v : over.children) {
        fvs.insert(v);
      }
      im.push(fvs);
      for (const auto &assumption : given.children) {
        im.add_assumption(
            Token(real_name, im.fresh_with_prefix("h")),
            assumption);
      }
      process_proof(deduce.at(0), proof, real_name);
      im.pop();
    } else if (p == "HAVE") {
      const auto name = pf.at(0).text;
      const auto proving = pf.at(1);
      im.add_theorem(
          Token(name, im.fix_name(name.text, "have")),
          im.get_theorem_by_value(proving));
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
      const auto rule = im.get_theorem_by_name(rule_name.text);
      const auto res = rule.partial_instantiate(kv_pairs);
      im.add_theorem(
          Token(new_name, im.fix_name(new_name.text, "have")),
          res);
    }

    // List all backwards goal groups
    else if (p == "HINT") {
      std::cout << "hint at " << pf.text.file << ":"
                << pf.text.line << "." << pf.text.col << "\n";
      const auto old_debug = debug;
      debug = false;
      for (const auto &p : im.get_all_facts()) {
        im.push();
        try {
          im.backward_apply(p.first, p.second, _goal);
          const auto goals = im.get_current_goals();
          if (goals.empty()) {
            std::cout << "`bw " << p.first << "` would close\n";
          } else {
            std::cout << "`bw " << p.first
                      << "` would create goal(s):\n";
            for (const auto &g : goals) {
              std::cout << "  " << g << '\n';
            }
          }
        } catch (std::runtime_error &) {
          if (debug) {
            std::cout << "`bw " << p.first
                      << "` is not viable\n";
          }
        }
        im.abort_frame();
      }
      debug = old_debug;
      std::cout << '\n';
    }

    else if (p == "SORRY") {
      std::cerr << "WARNING: Using 'sorry' to close goal "
                << _goal << "!\n";
      InferenceMaker::Theorem t;
      t.consequence = _goal;
      t.proof = ASTNode(Token(_goal.text, "SORRY"));
      im.add_theorem(
          Token(_goal.text, im.fresh_with_prefix("sorry")), t);
    }

    if (p == "LS" || debug) {
      std::cout << "ls at " << pf.text.file << ":"
                << pf.text.line << "." << pf.text.col << "\n";
      im.ls();
    }
  }

  // We must have proven it by now
  std::optional<InferenceMaker::Theorem> thm;
  if (im.has(_goal)) {
    thm = im.get_theorem_by_value(_goal);
  } else {
    const auto tok = _proof.text;
    std::cerr << "Unsolved goal: " << _goal
              << " at end of proof beginning at " << tok.file
              << ":" << tok.line << "." << tok.col << '\n';
    throw std::runtime_error("Proof does not solve its goal");
  }
  im.add_theorem(_name, *thm);
  return *thm;
}

void Verily::check_proof(const InferenceMaker::Theorem &_thm) {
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
    const auto facts = im.get_all_facts();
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
