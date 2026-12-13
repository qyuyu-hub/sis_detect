#include "sis_eval/batch.hpp"
#include "sis_eval/config.hpp"
#include "sis_eval/logger.hpp"
#include "sis_eval/module1.hpp"
#include "sis_eval/module2.hpp"
#include "sis_eval/module3.hpp"
#include "sis_eval/spp_stage.hpp"
#include "sis_eval/version.hpp"

#include <exception>
#include <iostream>
#include <optional>
#include <string>

namespace {

struct Options {
    std::string config_path = "config/config.yaml";
    bool help = false;
    bool version = false;
};

void print_help() {
    std::cout << "Usage: sis-eval [--config <path>] [--help] [--version]\n\n"
              << "Business parameters are read only from the YAML configuration file.\n"
              << "  --config <path>  configuration path (default: config/config.yaml)\n"
              << "  --help           show this help\n"
              << "  --version        show application version\n";
}

Options parse_options(int argc, char** argv) {
    Options options;
    bool config_seen = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--help" || argument == "-h") {
            options.help = true;
        } else if (argument == "--version" || argument == "-V") {
            options.version = true;
        } else if (argument == "--config") {
            if (config_seen) {
                throw std::runtime_error("--config may be specified only once");
            }
            if (i + 1 >= argc) {
                throw std::runtime_error("--config requires a path");
            }
            options.config_path = argv[++i];
            config_seen = true;
        } else {
            throw std::runtime_error("unknown argument: " + argument);
        }
    }
    return options;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const Options options = parse_options(argc, argv);
        if (options.help) {
            print_help();
            return 0;
        }
        if (options.version) {
            std::cout << sis_eval::kApplicationName << ' ' << sis_eval::kApplicationVersion << '\n';
            return 0;
        }

        const sis_eval::config::Config config = sis_eval::config::load_config(options.config_path);
        sis_eval::logging::Logger logger(sis_eval::logging::parse_level(config.project.log_level));
        logger.info("loaded config: " + options.config_path);
        logger.info("project.module=" + config.project.module);

        if (config.project.module == "1") {
            const auto result = sis_eval::app::run_module1(config, options.config_path, logger);
            return result.success ? 0 : 1;
        }
        if (config.project.module == "2") {
            const auto result = sis_eval::app::run_module2(config, options.config_path, logger);
            return result.success ? 0 : 1;
        }
        if (config.project.module == "3") {
            const auto result = sis_eval::app::run_module3_station_stage(config, options.config_path, logger);
            if (result.success) {
                logger.warn("module 3 station stage and SPP completed; coordinate comparison, fault confirmation, and IURE are not implemented yet");
            }
            return result.success ? 0 : 1;
        }
        if (config.project.module == "batch") {
            const auto result = sis_eval::app::run_batch(config, options.config_path, logger);
            if (result.success) {
                logger.info("annual suspected-fault database completed");
            }
            logger.warn("batch screening is orbit-plane only; IURE calculation is not implemented yet");
            return result.success ? 0 : 1;
        }
        if (config.project.module == "spp") {
            const auto result = sis_eval::app::run_spp_stage(config, options.config_path, logger);
            return result.success ? 0 : 1;
        }
        if (config.project.module == "all") {
            const auto first = sis_eval::app::run_module1(config, options.config_path, logger);
            if (!first.success) return 1;
            const auto second = sis_eval::app::run_module2(config, options.config_path, logger);
            if (!second.success) return 1;
            const auto third = sis_eval::app::run_module3_station_stage(config, options.config_path, logger);
            if (!third.success) return 1;
            logger.warn("module 3 station stage and SPP completed; coordinate comparison, fault confirmation, and IURE are not implemented yet");
            return 0;
        }
        logger.error("unsupported project.module: " + config.project.module);
        return 3;
    } catch (const std::exception& error) {
        std::cerr << "[ERROR] " << error.what() << '\n';
        return 2;
    }
}



