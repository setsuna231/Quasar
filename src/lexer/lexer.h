#ifndef LEXER_H
#define LEXER_H

typedef enum
{
    QTOKEN_PRINT,
    QTOKEN_LPAREN,   // )
    QTOKEN_RPAREN,   // (
    QTOKEN_LBRACE,   // }
    QTOKEN_RBRACE,   // {
    QTOKEN_LBRACKET, // [
    QTOKEN_RBRACKET, // ]
    QTOKEN_INTEGER,
    QTOKEN_FLOAT,
    QTOKEN_STRING,
    QTOKEN_CHAR,
    QTOKEN_IDENTIFIER,
    QTOKEN_TYPE_INT,
    QTOKEN_TYPE_FLOAT,
    QTOKEN_TYPE_STRING,
    QTOKEN_TYPE_CHAR,
    QTOKEN_TYPE_BOOL,
    QTOKEN_TRUE,
    QTOKEN_FALSE,
    QTOKEN_SEMICOLON,
    QTOKEN_COMMA,
    QTOKEN_LET,
    QTOKEN_COLON,
    QTOKEN_EQUALS,
    QTOKEN_EOF,
    QTOKEN_PLUS,      // +
    QTOKEN_MINUS,     // -
    QTOKEN_STAR,      // *
    QTOKEN_SLASH,     // /
    QTOKEN_PERCENT,   // %
    QTOKEN_POWER,     // **
    QTOKEN_FLOOR_DIV, // //
    QTOKEN_LT,        // <
    QTOKEN_GT,        // >
    QTOKEN_LT_EQ,     // <=
    QTOKEN_GT_EQ,     // >=
    QTOKEN_EQ_EQ,     // ==
    QTOKEN_NOT_EQ,    // !=
    QTOKEN_AND,       // &&
    QTOKEN_OR,        // ||
    QTOKEN_NOT,       // ! (unary not)
    QTOKEN_IF,
    QTOKEN_ELIF,
    QTOKEN_ELSE,
    QTOKEN_WHILE,
    QTOKEN_REPEAT, // for do-while
    QTOKEN_UNTIL,
    QTOKEN_INC,      // for ++
    QTOKEN_DEC,      // for --
    QTOKEN_PLUS_EQ,  // for +=
    QTOKEN_MINUS_EQ, // for -=
    QTOKEN_STAR_EQ,  // for *=
    QTOKEN_SLASH_EQ, // for /=
    QTOKEN_MOD_EQ,   // for %=
    QTOKEN_POW_EQ,   // for **=
    QTOKEN_FLDIV_EQ, // for //=
    QTOKEN_FOR,
    QTOKEN_BREAK,
    QTOKEN_CONTINUE,
    QTOKEN_MATCH,
    QTOKEN_CASE,
    QTOKEN_DEFAULT,
    QTOKEN_INPUT,
    QTOKEN_TO_INT,    // for to_int
    QTOKEN_TO_FLOAT,  // for to_float
    QTOKEN_TO_STRING, // for to_string
    QTOKEN_TO_CHAR,   // for to_char
    QTOKEN_TO_BOOL,   // for to_bool
    QTOKEN_RETURN,
    QTOKEN_FALLTHROUGH, // for fallthough
    QTOKEN_FUNC,        // for func
    QTOKEN_ARROW,       // for ->
    QTOKEN_TYPE_VOID,   // for void
    QTOKEN_STRUCT,
    QTOKEN_DOT,
    QTOKEN_ENUM,
    QTOKEN_AMP,  // single &
    QTOKEN_NULL, // null keyword
    QTOKEN_CAST,
    QTOKEN_UNKNOWN
} QTokenType;

typedef struct
{
    QTokenType type;
    int value;
    double floatValue;
    char *str;
    int line;
    int col;
} Token;

Token get_next_token(const char *source, int *pos);

#endif