/**
 * @file librefish.h
 * @brief The program's identity: names, version and project links, used in
 *        help text, 'librefish meta' and the man page.
 *
 * PROGRAM_NAME is joined into string literals at compile time
 * ("Usage: " PROGRAM_NAME " ..."), so it must stay a string literal.
 */
#ifndef LIBREFISH_H
#define LIBREFISH_H

/** @brief The project name, as written in prose. */
#define SOFTWARE_NAME   "LibreFish"
/** @brief The command name users type. */
#define PROGRAM_NAME    "librefish"
/** @brief The author, shown by 'librefish meta'. */
#define PROGRAM_AUTHOR  "Jacob Marino (JX)"
/** @brief The program version (semantic versioning). */
#define VERSION         "0.1.0"
/** @brief The project website. */
#define URL             "https://librefish.org"
/** @brief The documentation website. */
#define DOCS_URL        "https://librefish.org/docs/tools"
/** @brief Where the public database can be downloaded. */
#define DB_URL          "https://librefish.org/downloads/fish.db"
/** @brief The source code repository. */
#define SOURCE_CODE_URL "https://github.com/jamfoss/librefish-utils"
/** @brief The developer documentation in the repository. */
#define SOURCE_CODE_DOCS_URL \
    "https://github.com/jamfoss/librefish-utils/tree/main/docs"

#endif
