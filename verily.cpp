/**
 * @brief CLI for verily
 */

#include "src/cli.hpp"
#include "src/inference.hpp"
#include "src/packages.hpp"
#include "src/parse.hpp"
#include <cassert>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

/// A filepath used when none is provided
const static std::filesystem::path null_fp =
    "NO_FP_GIVEN.verily";

void print_help() {
  // clang-format off
  std::cout <<
    "+-----------------------------------------------------+\n"
    "|                       Verily                        |\n"
    "+-----------------------------------------------------+\n"
    "               A dogmatic theorem prover.              \n"
    "                MIT License, 2025-2026.                \n"
    "                                                       \n"
    " CLI flag          | Default | Meaning                 \n"
    "-------------------|---------|-------------------------\n"
    " --debug           | false   | Toggles main debug mode \n"
    " --parse-debug     | false   | Toggles parser debug    \n"
    " --json            | false   | Toggles JSON mode       \n"
    " --inferrule       | none    | Sets latex mode         \n"
    " --fitch           | none    | Sets latex mode         \n"
    " --help            |         | Prints this text        \n"
    "                                                       \n"
    "You can give it a filepath as an argument, in which    \n"
    "case that file will be analyzed. If no filepath is     \n"
    "provided, it will read from stdin in a REPL interface. \n"
    "                                                       \n"
    "Version " << version << "\n"
  ;
  // clang-format on
}

int main(int argc, char *argv[]) {
  bool time = false;
  bool json = false;
  std::string latex_mode = "NULL";
  std::list<std::filesystem::path> fps;
  Verily verily;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--debug") {
      verily.debug = !verily.debug;
    } else if (arg == "--parse-debug") {
      verily.parser.debug = !verily.parser.debug;
    } else if (arg == "--time") {
      time = !time;
    } else if (arg == "--json") {
      json = !json;
    } else if (arg == "--inferrule") {
      latex_mode = "inferrule";
    } else if (arg == "--fitch") {
      latex_mode = "fitch";
    } else if (arg == "--help") {
      print_help();
      return 1;
    } else if (arg == "--version") {
      std::cout << version << '\n';
      return 0;
    }

    else if (arg.starts_with("--")) {
      std::cout << "Unknown flag '" << arg
                << "'. Use '--help' to get help.\n";
      return 2;
    }

    else {
      fps.push_back(arg);
    }
  }

  verily.meta_handler = [&](Verily &_c,
                            const ASTNode &_call) -> void {
    const auto setting = _call.children.at(0).text;

    if (setting == "debug") {
      _c.debug = !_c.debug;
      verily.parser.debug = verily.debug;
    } else if (setting == "time") {
      time = !time;
    } else if (setting == "debug=true") {
      _c.debug = true;
      verily.parser.debug = verily.debug;
    } else if (setting == "debug=false") {
      _c.debug = false;
      verily.parser.debug = verily.debug;
    } else if (setting == "time=true") {
      time = true;
    } else if (setting == "time=false") {
      time = false;
    }

    else if (setting.starts_with("require:")) {
      // Can be of form "require:std>=0.1" or "require:std"
      const auto spec =
          setting.substr(std::string("require:").size());
      const auto start_of_op = spec.find_first_of("=<>");
      if (start_of_op == spec.npos) {
        if (!verily.package_manager.has(spec)) {
          throw std::runtime_error(
              "Package '" + spec +
              "' is required, but not present");
        }
      } else {
        const auto start_of_version =
            spec.find_first_of("0123456789.", start_of_op);
        const auto name = spec.substr(0, start_of_op);
        const auto op = spec.substr(
            start_of_op, start_of_version - start_of_op);
        const auto version = PackageVersion::from_str(
            spec.substr(start_of_version));

        if (op == "==") {
          verily.package_manager.restrict_version_ge(name,
                                                     version);
          verily.package_manager.restrict_version_lt(
              name, version.next());
        } else if (op == "<=") {
          verily.package_manager.restrict_version_lt(
              name, version.next());
        } else if (op == ">=") {
          verily.package_manager.restrict_version_ge(name,
                                                     version);
        } else {
          throw std::runtime_error("Invalid operation '" + op +
                                   "' in package spec " + spec);
        }
      }
    }

    else {
      std::cout << "WARNING: Unknown setting '" << setting
                << "'\n";
    }
  };

  std::chrono::high_resolution_clock::time_point start, stop;
  try {
    if (!fps.empty()) {
      if (time) {
        start = std::chrono::high_resolution_clock::now();
      }
      for (const auto &f : fps) {
        verily.do_file(f, std::filesystem::current_path());
      }
      if (time) {
        stop = std::chrono::high_resolution_clock::now();
      }
    }

    else {
      // CLI mode
      if (time) {
        std::cout << "WARNING: Cannot time in CLI mode\n";
        time = false;
      }

      std::cout << "Verily CLI mode: CTL+D / EOF to exit.\n";

      std::string cur_statement;
      bool is_running = true;
      while (!std::cin.eof() && is_running) {
        std::string line;

        if (cur_statement.empty()) {
          std::cout << "> ";
        }

        std::getline(std::cin, line);
        if (!cur_statement.empty()) {
          cur_statement += '\n';
        }
        cur_statement += line;

        if (cur_statement.ends_with(';')) {
          if (verily.debug) {
            std::cout << "Processing CLI statement "
                      << cur_statement << "\n";
          }
          try {
            verily.append_parse(cur_statement, null_fp);
            while (!verily.parser.ts.done()) {
              const auto stmt = verily.parser.parse_statement();
              if (stmt.text == "HELP") {
                print_help();
              } else if (stmt.text == "QUIT") {
                is_running = false;
                break;
              }
              verily.process_statement(stmt, null_fp);
            }
          } catch (std::runtime_error &_e) {
            std::cout << "Caught error: " << _e.what() << "\n";
          } catch (...) {
            std::cout << "Unknown error!\n";
          }
          cur_statement.clear();
        }
      }
      if (!cur_statement.empty()) {
        std::cout << "WARNING: Discarding partial statement "
                  << cur_statement << "\n";
      }
    }
  } catch (std::runtime_error &_e) {
    if (verily.parser.ts.locs.empty()) {
      std::cerr << "Error:\n";
    } else {
      std::cerr << "ERROR near " << locstr(verily.parser.loc())
                << ":\n";
    }
    std::cerr << _e.what() << '\n';
    return 7;
  }

  verily.ls();

  const auto facts = verily.im.get_all_facts();

  std::cout << '\n';
  for (const auto &thm : facts) {
    std::cout << "Verifying " << thm.first << "...\n";
    check_proof(thm.second.thm, thm.second.pf);
  }

  if (json) {
    std::ofstream json("verily_proofs.json");
    json << "[";
    bool first = true;
    for (const auto &thm : facts) {
      if (first) {
        first = false;
      } else {
        json << ",";
      }
      json << "{\"name\": \"" << thm.first << "\", \"proof\": ";
      pf_to_json(json, thm.second);
      json << "}";
    }
    json << "]";
  }
  if (latex_mode == "inferrule") {
    std::ofstream json("verily_proofs.tex");
    for (const auto &thm : facts) {
      pf_to_latex_inferrule(json, thm.second);
    }
  } else if (latex_mode == "fitch") {
    std::ofstream json("verily_proofs.tex");
    for (const auto &thm : facts) {
      pf_to_latex_fitch(json, thm.second);
    }
  }

  if (time) {
    const auto elapsed_us =
        std::chrono::duration_cast<std::chrono::microseconds>(
            stop - start)
            .count();
    std::cout << "Took " << (elapsed_us / 1'000.0) << "ms\n"
              << "\n";
  }

  return 0;
}
