#include "cli.hpp"
#include "parse.hpp"
#include "trusted.hpp"
#include <cassert>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <variant>
#include <vector>

std::string locstr(const Token &_t) {
  return _t.file.string() + ":" + std::to_string(_t.line) +
         "." + std::to_string(_t.col);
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

    if (debug) {
      std::cout << "Adding axiom " << name << ": " << ir
                << '\n';
    }

    im.add_axiom(name, ir);
  } else if (_stmt.text.text == "THEOREM") {
    const auto over = _stmt.children.at(0);
    const auto given = _stmt.children.at(1);
    const auto deduce = _stmt.children.at(2);
    const auto proof = _stmt.children.at(3);
    const auto name = _stmt.children.at(4).text;
    const auto real_name =
        name.text == ""
            ? Token(deduce.text, im.fresh_with_prefix("t"))
            : name;

    if (debug) {
      std::cout << "Theorem over " << over << "\ngiven "
                << given << "\ndeduce " << deduce << "\nby "
                << proof << "\n w/ name " << real_name << '\n';
    }

    try {
      std::set<ASTNode> fvs;
      for (const auto &v : over.children) {
        fvs.insert(v);
      }
      im.push(fvs);
      for (const auto &assumption : given.children) {
        if (debug) {
          std::cout << "Adding assumption " << assumption
                    << '\n';
        }
        im.add_assumption(
            Token(real_name, im.fresh_with_prefix("h")),
            InferenceRule({}, {}, assumption));
      }

      if (debug) {
        std::cout << "im state when going into theorem:\n";
        im.ls(std::cout);
      }
      process_proof(deduce.children.at(0), proof, real_name);
      im.pop();
    } catch (std::runtime_error &e) {
      throw std::runtime_error(
          "While processing proof beginning at " +
          locstr(_stmt.text) + ":\n" + e.what());
    }
  } else if (_stmt.text.text == "SANDBOX") {
    // Theorems w/o goals or names
    const auto over = _stmt.children.at(0);
    const auto given = _stmt.children.at(1);
    const auto proof = _stmt.children.at(2);

    if (debug) {
      std::cout << "Sandbox over " << over << "\ngiven "
                << given << "\nby " << proof << '\n';
    }

    std::set<ASTNode> fvs;
    for (const auto &v : over.children) {
      fvs.insert(v);
    }
    im.push(fvs);
    for (const auto &assumption : given.children) {
      im.add_assumption(
          Token(_stmt.text, im.fresh_with_prefix("h")),
          InferenceRule({}, {}, assumption));
    }
    process_proof(ASTNode(Token(_stmt.text, "NULL")), proof,
                  Token(_stmt.text, "sandbox"));
    // Don't store the results
    im.abort_frame();
  } else if (_stmt.text.text == "NULL") {
    return;
  } else if (_stmt.text.text == "SCOPE") {
    im.push();
    for (const auto &stmt : _stmt.children) {
      process_statement(stmt, _cur_path);
    }
    im.pop();
  } else if (_stmt.text.text == "LS") {
    ls();
  } else if (_stmt.text.text == "INCLUDE") {
    const auto written = _stmt.children.front().text.text;
    do_file(written);
  } else if (_stmt.text.text == "META") {
    meta_handler(*this, _stmt);
  } else if (_stmt.text.text == "NOTATION") {
    const auto name = _stmt.children.at(0).text.text;
    const auto fvs = _stmt.children.at(1);
    const auto input_pattern = _stmt.children.at(2);
    const auto raw_output_pattern =
        _stmt.children.at(3).children.at(0);
    const auto before = _stmt.children.at(4);

    assert(raw_output_pattern.text.text == "_");
    assert(raw_output_pattern.children.at(0).children.empty());
    ASTNode output_pattern(
        raw_output_pattern.children.at(0).text);
    for (size_t i = 1; i < raw_output_pattern.children.size();
         ++i) {
      output_pattern.children.push_back(
          raw_output_pattern.children.at(i));
    }

    std::set<ASTNode> real_fvs;
    for (const auto &fv : fvs.children) {
      real_fvs.insert(fv);
    }
    InferenceRule info(real_fvs, input_pattern.children,
                       output_pattern);

    // Find where to put it
    auto pos = parser.order_of_operations.end();

    if (!before.children.empty()) {
      const auto b = before.children.at(0).text.text;
      pos = parser.order_of_operations.begin();
      while (pos != parser.order_of_operations.end() &&
             pos->first != b) {
        ++pos;
      }
    }

    // Insert it
    parser.order_of_operations.insert(
        pos, std::make_pair(name, info));
  } else {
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
    if (std::holds_alternative<Assumption>(*p.second.pf)) {
      ++n_axioms;
    }

    std::cout << " " << p.first << ": " << p.second << '\n';
  }
  std::cout << "Total axioms: " << n_axioms << '\n';
}

void Verily::process_proof(const ASTNode &_goal,
                           const ASTNode &_proof,
                           const Token &_name) {
  if (debug) {
    std::cout << "Checking if " << _proof << " proves " << _goal
              << '\n';
  }
  ASTNode goal = _goal;

  im.open_goal(goal);
  if (_proof.text.text != "PROOF") {
    throw std::runtime_error(
        "Cannot construct proof from block with label '" +
        _proof.text.text + "'!");
  }

  for (const auto &pf : _proof.children) {
    try {
      if (debug) {
        std::cout << "On statement " << pf
                  << " w/ current goal " << goal << '\n';
      }

      if (im.get_current_goals().empty() &&
          pf.text.text != "LS") {
        std::cerr << "WARNING: No goals remain! Ignoring " << pf
                  << "\n";
        continue;
      }

      const auto p = pf.text.text;
      if (p == "FORWARD") {
        const auto rule_name = pf.children.at(0).text;
        const auto on = pf.children.at(1);
        const auto as = Token(
            pf.children.at(2).text,
            im.fix_name(pf.children.at(2).text.text, "fw"));
        if (debug) {
          std::cout << "fw using rule " << rule_name << " on "
                    << on << " as " << as << '\n';
        }
        im.duplicate_theorem(rule_name, as);
        size_t i = 0;
        for (const auto &arg : on.children) {
          if (arg != ASTNode(Token("_", "", 0, 0))) {
            const auto arg_name = arg.text;
            im.partially_apply(as, i, arg_name, as);
          } else {
            ++i;
          }
        }
      } else if (p == "REWRITE") {
        const auto rule_name = pf.children.at(0).text;
        const auto on = pf.children.at(1).children.at(0).text;
        const auto as = pf.children.at(2).text;
        if (debug) {
          std::cout << "rw using rule " << rule_name << " on "
                    << on << " as " << as << '\n';
        }
        im.rewrite(rule_name, on, as);
      } else if (p == "BACKWARD") {
        const auto rule_name = pf.children.at(0).text;
        const auto rule =
            im.get_theorem_by_name(rule_name.text);
        if (debug) {
          std::cout << "bw using rule " << rule_name << " on "
                    << goal << '\n';
        }
        im.backward_apply(rule_name, rule, goal);
        if (im.get_current_goals().empty()) {
          return;
        }
        goal = im.get_current_goals().front();
      } else if (p == "WTS") {
        const auto goal = pf.children.at(0);
        const auto proof = pf.children.at(1);
        if (debug) {
          std::cout << "setting goal from " << goal << " to "
                    << goal << '\n';
        }
        process_proof(
            goal, proof,
            Token(goal.text, im.fresh_with_prefix("wts")));
      } else if (p == "THEOREM") {
        const auto over = pf.children.at(0);
        const auto given = pf.children.at(1);
        const auto deduce = pf.children.at(2);
        const auto proof = pf.children.at(3);
        const auto name = pf.children.at(4).text;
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
              InferenceRule({}, {}, assumption));
        }
        process_proof(deduce.children.at(0), proof, real_name);
        im.pop();
      } else if (p == "HAVE") {
        const auto name = pf.children.at(0).text;
        const auto proving = pf.children.at(1);
        if (debug) {
          std::cout << "giving proof of " << proving << " name "
                    << name << '\n';
        }
        im.name_theorem(InferenceRule({}, {}, proving), name);
      } else if (p == "USE") {
        // use ... as ... in ... as ...
        const auto vk_pairs = pf.children.at(0).children;
        auto rule_name = pf.children.at(1).text;
        const auto as = pf.children.at(2);
        im.duplicate_theorem(rule_name, as.text);
        for (const auto &child : vk_pairs) {
          const auto key = child.children.at(1);
          const auto value = child.children.at(0);
          im.partially_instantiate(as.text, key, value,
                                   as.text);
        }
      }

      else if (p == "SWEEP") {
        // Apply everything to everything for some number of
        // rounds
        std::cout << "WARNING: Invoking sweep! You should "
                     "replace this with these explicit fw "
                     "statements:\n";

        const auto n = pf.children.at(0).text.text;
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
            if (rule.second.thm.requirements.empty()) {
              continue;
            }
            for (const auto &arg : facts) {
              if (!arg.second.thm.requirements.empty() ||
                  !arg.second.thm.free_variables.empty()) {
                continue;
              }
              Subs subs;
              const auto res = rule.second.thm.partial_apply(
                  0, arg.second.thm.consequence, subs);
              if (res.has_value() &&
                  !im.get_theorem_by_value(res.value())
                       .has_value()) {
                const auto name = im.fresh_with_prefix("t");
                im.partially_apply(rule.first, 0, arg.first,
                                   Token(pf.text, name));

                std::cout << "fw " << rule.first << " on "
                          << arg.first << " as " << name
                          << '\n';
              }
            }
          }

          // Note: Sweep never changes the goal
          if (im.get_theorem_by_value(
                    InferenceRule({}, {}, goal))
                  .has_value()) {
            std::cout << "WARNING: Halting sweep after "
                      << cur_round << '\n';
            break;
          }
        }
      }

      // List all backwards goal groups
      else if (p == "HINT") {
        std::cout << "hint at " << locstr(pf.text) << "\n";
        const auto old_debug = debug;
        debug = false;
        for (const auto &p : im.get_all_facts()) {
          im.push();
          try {
            im.backward_apply(p.first, p.second, goal);
            const auto goals = im.get_current_goals();
            if (goals.empty()) {
              std::cout << "`bw " << p.first
                        << "` would close\n";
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
      } else if (p == "SORRY") {
        std::cerr << "WARNING: Using 'sorry' to close goal "
                  << goal << "!\n";
        im.add_axiom(pf.text, InferenceRule({}, {}, goal));
      }

      if (p == "LS" || debug) {
        std::cout << "ls at " << locstr(pf.text) << "\n";
        im.ls(std::cout);
      }
    } catch (std::runtime_error &e) {
      throw std::runtime_error("Near " + locstr(pf.text) +
                               ":\n" + e.what());
    }
  }
}

void Verily::check_proof(
    const InferenceRule &_thm,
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
      std::cerr << "Expected " << thm << ", but saw "
                << res.value() << '\n';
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

      std::cerr << "Offender: " << v.value << '\n';
      std::cerr << "Context: {\n";
      for (const auto &a : _assumptions) {
        std::cerr << '\t' << a << '\n';
      }
      std::cerr << "}\n";

      throw std::runtime_error(
          "Proof construction failure: Illegal assumption");
    }
  }

  else if (std::holds_alternative<AbstractionStep>(pf)) {
    const auto v = std::get<AbstractionStep>(pf);

    auto assumptions = _assumptions;
    for (const auto &a : v.r.requirements) {
      assumptions.insert(
          InferenceRule(v.r.free_variables, {}, a));
    }

    check_proof(
        InferenceRule(v.r.free_variables, {}, v.r.consequence),
        v.pf, assumptions);
  }

  else {
    throw std::runtime_error(
        "Internal error: Unexpected proof type during theorem "
        "construction");
  }
}
