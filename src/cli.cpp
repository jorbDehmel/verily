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
#include <variant>
#include <vector>

void Verily::json(std::ostream &_strm) const {
  throw std::runtime_error("Unimplemented");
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
    im.add_assumption(name, ir);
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

  im.open_goal(_goal);
  if (_proof.text.text != "PROOF") {
    throw std::runtime_error(
        "Cannot construct proof from block with label '" +
        _proof.text.text + "'!");
  }

  // Check proof
  for (const auto &pf : _proof.children) {
    if (debug) {
      std::cout << "On statement " << pf << " w/ current goal "
                << _goal << '\n';
    }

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

      const auto as_name =
          as.empty() ? Token(as.text, im.fresh_with_prefix("l"))
                     : as.at(0).text;

      im.duplicate_theorem(rule_name, as_name);

      size_t i = 0;
      for (const auto &arg : on.children) {
        if (arg != ASTNode(Token("_", "", 0, 0))) {
          const auto arg_name = arg.text;
          im.partially_apply(as_name, i, arg_name, as_name);
        } else {
          ++i;
        }
      }
    }

    // else if (p == "SWEEP") {
    //   // Apply everything to everything for some number of
    //   // rounds
    //   std::cout
    //       << "WARNING: Invoking sweep! You should "
    //          "replace this with explicit fw statements!\n";

    //   const std::function<bool(
    //       const InferenceRule &,
    //       const std::list<
    //           std::pair<Token, InferenceMaker::Theorem>> &,
    //       const Token &, const std::vector<ASTNode> &)>
    //       apply_all =
    //           [&](const InferenceRule &_r,
    //               const std::list<
    //                   std::pair<Token,
    //                   InferenceMaker::Theorem>> _facts,
    //               const Token &_rule_name,
    //               const std::vector<ASTNode> &_antecedents)
    //       -> bool {
    //     if (_r.requirements.empty()) {
    //       const auto thm = _r.consequence;
    //       if (im.has(thm)) {
    //         return false;
    //       }
    //       im.add_theorem(
    //           Token(_rule_name, im.fresh_with_prefix("s")),
    //           InferenceMaker::Theorem(
    //               {}, {}, thm,
    //               ASTNode(_rule_name, _antecedents)));
    //       return true;
    //     }
    //     bool out = false;
    //     for (const auto &fact : _facts) {
    //       // Replace first antecedent with this fact if
    //       // possible. If not, continue.
    //       std::set<ASTNode> fvs = _r.free_variables;
    //       std::list<std::pair<ASTNode, ASTNode>> subs;
    //       if (fact.second.consequence.is_of_form(
    //               _r.requirements.front(), fvs, subs)) {
    //         // Adjust rule
    //         InferenceRule modified_rule;
    //         modified_rule.consequence =
    //             _r.consequence.replace(subs);
    //         modified_rule.free_variables = fvs;
    //         for (size_t i = 1; i < _r.requirements.size();
    //              ++i) {
    //           modified_rule.requirements.push_back(
    //               _r.requirements.at(i).replace(subs));
    //         }

    //         // Recurse
    //         std::vector<ASTNode> modified_antecedents =
    //             _antecedents;
    //         modified_antecedents.push_back(
    //             fact.second.consequence);
    //         out |= apply_all(modified_rule, _facts,
    //         _rule_name,
    //                          modified_antecedents);
    //       }
    //     }
    //     return out;
    //   };

    //   const auto n = pf.at(0).text.text;
    //   bool inf = false;
    //   size_t rounds = 0;
    //   if (n == "inf") {
    //     inf = true;
    //   } else {
    //     try {
    //       rounds = std::stoull(n);
    //     } catch (...) {
    //       throw std::runtime_error(
    //           "Invalid argument '" + n +
    //           "' to sweep: Must be a number or inf");
    //     }
    //   }

    //   bool progress = true;
    //   for (size_t cur_round = 0;
    //        (inf || cur_round < rounds) && progress;
    //        ++cur_round) {
    //     const auto facts = im.get_all_facts();
    //     for (const auto &rule : facts) {
    //       // Apply to all combinations of facts
    //       progress |=
    //           apply_all(rule.second, facts, rule.first, {});
    //     }

    //     // Note: Sweep never changes the goal
    //     if (im.get_theorem_by_value(_goal).has_value()) {
    //       std::cout << "WARNING: Halting sweep after "
    //                 << cur_round << '\n';
    //       break;
    //     }
    //   }
    // }

    else if (p == "REWRITE") {
      const auto rule_name = pf.at(0).text;
      const auto on = pf.at(1).at(0).text;
      const auto as = pf.at(2);
      const auto as_name =
          as.empty() ? Token(as.text, im.fresh_with_prefix("l"))
                     : as.at(0).text;
      im.rewrite(rule_name, on, as_name);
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
      im.name_theorem(proving, name);
    } else if (p == "USE") {
      // use ... as ... in ... as ...
      const auto vk_pairs = pf.at(0).children;
      auto rule_name = pf.at(1).text;
      const auto as = pf.at(2);

      const auto as_name =
          as.empty() ? Token(as.text, im.fresh_with_prefix("l"))
                     : as.at(0).text;

      im.duplicate_theorem(rule_name, as_name);

      for (const auto &child : vk_pairs) {
        const auto key = child.at(1);
        const auto value = child.at(0);
        im.partially_instantiate(as_name, key, value, as_name);
      }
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
      im.add_assumption(pf.text, _goal);
    }

    if (p == "LS" || debug) {
      std::cout << "ls at " << pf.text.file << ":"
                << pf.text.line << "." << pf.text.col << "\n";
      im.ls();
    }
  }
}

/*
Derived theorem

is_raining,
(implies is_raining (not is_sunny))
  |- (not (not (not is_sunny)))

(pf:
  app
    For all {p}: p |- (not (not p))
    (pf: assumption)
  on 0 (not is_sunny)
    (pf:
      app
        For all {q}: (implies is_raining q) |- q
        (pf:
          app
            For all {p, q}: p, (implies p q) |- q
            (pf: assumption)
          on 0 is_raining
            (pf: assumption)
        )
      on 0 (implies is_raining (not is_sunny))
        (pf: assumption)
    )
)
*/

void Verily::check_proof(const InferenceMaker::Theorem &_thm) {
  const auto thm = _thm.thm;
  const auto pf = *_thm.pf;
  if (std::holds_alternative<ApplicationStep>(pf)) {
    const auto v = std::get<ApplicationStep>(pf);
    check_proof(InferenceMaker::Theorem(v.r, v.r_pf));
    check_proof(InferenceMaker::Theorem(
        InferenceRule({}, {}, v.arg), v.arg_pf));
    const auto res = v.r.partial_apply(v.arg_index, v.arg);
    if (res != thm) {
      std::cerr << "Expected " << thm << ", but saw ";
      if (res.has_value()) {
        std::cerr << res.value();
      } else {
        std::cerr << "(FAILURE)";
      }
      std::cerr << '\n';
      throw std::runtime_error(
          "Proof check failure: Invalid application");
    }
  } else if (std::holds_alternative<InstantiationStep>(pf)) {
    const auto v = std::get<InstantiationStep>(pf);
    check_proof(InferenceMaker::Theorem(v.r, v.r_pf));
    const auto res =
        v.r.partial_instantiate(v.fv, v.replacement);
    if (res != thm) {
      std::cerr << "Expected " << thm << ", but saw " << res
                << '\n';
      throw std::runtime_error(
          "Proof check failure: Invalid instantiation");
    }
  } else if (std::holds_alternative<RewriteStep>(pf)) {
    const auto v = std::get<RewriteStep>(pf);
    check_proof(InferenceMaker::Theorem(v.r, v.r_pf));
    check_proof(InferenceMaker::Theorem(
        InferenceRule({}, {}, v.arg), v.arg_pf));
    bool dummy = false;
    const auto res = v.r.rewrite(v.arg, dummy);
    if (InferenceRule({}, {}, res) != thm) {
      std::cerr << "Expected " << thm << ", but saw " << res
                << '\n';
      throw std::runtime_error(
          "Proof check failure: Invalid rewrite");
    }
  } else if (std::holds_alternative<Assumption>(pf)) {
    const auto v = std::get<Assumption>(pf);
    if (v.value != thm) {
      std::cerr << "Cannot use assumption " << v.value
                << " to prove thm " << _thm << '\n';
      throw std::runtime_error(
          "Proof check failure: Invalid assumption");
    }
  } else {
    std::cerr << "Offender: " << _thm << '\n';
    throw std::runtime_error(
        "Internal error: Unexpected proof type");
  }
}
