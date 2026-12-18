#define _POSIX_C_SOURCE 200809L
#include "parser/parser.h"
#include "lexer/lexer.h"
#include "symtab/symtab.h"
#include "error/error.h"
#include "type/type.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

static const char *g_source;
static int g_pos;
static Token g_current;
static Type *g_current_func_return_type = NULL;
static bool g_inside_function = false;
static int g_loop_depth = 0;
static int g_breakable_depth = 0;

#define ERROR_AT(...) parser_error_report(g_current.line, g_current.col, __VA_ARGS__)
#define WARNING_AT(...) parser_warning_report(g_current.line, g_current.col, __VA_ARGS__)

static ASTNode *parse_expression(void);
static ASTNode *parse_statement(void);
static ASTNode *parse_primary(void);
static ASTNode *parse_unary(void);
static ASTNode *parse_relational(void);
static ASTNode *parse_logical_and(void);
static ASTNode *parse_logical_or(void);
static ASTNode *parse_block(void);
static ASTNode *parse_if_statement(void);
static ASTNode *parse_while_statement(void);
static ASTNode *parse_repeat_until_statement(void);
static ASTNode *parse_postfix(void);
static ASTNode *parse_for_statement(void);
static ASTNode *parse_break_statement(void);
static ASTNode *parse_continue_statement(void);
static ASTNode *parse_match_statement(void);
static ASTNode *parse_statement_list_until(const QTokenType terminals[], int n);
static ASTNode *parse_single_let(void);
static ASTNode *parse_return_statement(void);
static ASTNode *parse_fallthrough_statement(void);
static ASTNode *parse_func_def(void);
static ASTNode *parse_func_call(const char *name);
static ASTNode *parse_struct_def(void);
static ASTNode *parse_enum_def(void);

static Type *expr_type(ASTNode *node);
static Type *parse_type(void);
static void build_print_format(ASTNode *print_node);
static bool variable_in_expr(ASTNode *node, const char *name);
static bool variable_in_stmt(ASTNode *stmt, const char *name);
static void advance(void);
static bool expect(QTokenType type, const char *context);
int parser_error_count(void);
static int parse_errors = 0;

static Type *infer_type(ASTNode *node)
{
    if (!node)
        return type_primitive(TYPE_INT);

    switch (node->type)
    {
    case AST_INTEGER:
        return type_primitive(TYPE_INT);
    case AST_FLOAT:
        return type_primitive(TYPE_FLOAT);
    case AST_STRING:
        return type_primitive(TYPE_STRING);
    case AST_CHAR:
        return type_primitive(TYPE_CHAR);
    case AST_BOOL:
        return type_primitive(TYPE_BOOL);
    case AST_VARIABLE:
        return node->varType ? node->varType : type_primitive(TYPE_INT);

    case AST_BINARY:
    {
        Type *left = infer_type(node->data.binary.left);
        Type *right = infer_type(node->data.binary.right);
        BinaryOp op = node->data.binary.op;

        if (op == OP_POW)
            return type_primitive(TYPE_FLOAT);
        if (op == OP_EQ || op == OP_NE || op == OP_LT || op == OP_GT ||
            op == OP_LE || op == OP_GE || op == OP_AND || op == OP_OR)
            return type_primitive(TYPE_BOOL);

        if (op == OP_ADD && type_is_primitive(left, TYPE_STRING) &&
            type_is_primitive(right, TYPE_STRING))
            return type_primitive(TYPE_STRING);

        if (op == OP_MUL)
        {
            if ((type_is_primitive(left, TYPE_STRING) && type_is_primitive(right, TYPE_INT)) ||
                (type_is_primitive(left, TYPE_INT) && type_is_primitive(right, TYPE_STRING)))
                return type_primitive(TYPE_STRING);
        }

        // Pointer Arithmetic
        if (op == OP_ADD)
        {
            if (left && left->kind == TYPE_POINTER && type_is_primitive(right, TYPE_INT))
                return left;
            if (right && right->kind == TYPE_POINTER && type_is_primitive(left, TYPE_INT))
                return right;
        }
        if (op == OP_SUB)
        {
            if (left && left->kind == TYPE_POINTER && type_is_primitive(right, TYPE_INT))
                return left;
            if (left && left->kind == TYPE_POINTER && right &&
                right->kind == TYPE_POINTER && type_equal(left, right))
                return type_primitive(TYPE_INT);
        }

        if (op == OP_ADD || op == OP_SUB || op == OP_MUL || op == OP_DIV ||
            op == OP_MOD || op == OP_FLDIV)
        {
            if (type_is_primitive(left, TYPE_FLOAT) || type_is_primitive(right, TYPE_FLOAT))
                return type_primitive(TYPE_FLOAT);
            return type_primitive(TYPE_INT);
        }

        if (op == OP_ASSIGN)
            return left;
        /* ... compound assignment ... */
        return type_primitive(TYPE_INT);
    }

    case AST_UNARY:
        if (node->data.unary.op == UNARY_DEREF)
        {
            Type *t = infer_type(node->data.unary.operand);
            if (t && t->kind == TYPE_POINTER)
                return t->as.pointer.element;
            return type_primitive(TYPE_INT); /* fallback */
        }
        if (node->data.unary.op == UNARY_ADDR_OF)
            return type_pointer(infer_type(node->data.unary.operand));
        if (node->data.unary.op == UNARY_NOT)
            return type_primitive(TYPE_BOOL);
        if (node->data.unary.op == UNARY_PRE_INC || node->data.unary.op == UNARY_PRE_DEC ||
            node->data.unary.op == UNARY_POST_INC || node->data.unary.op == UNARY_POST_DEC)
            return infer_type(node->data.unary.operand);
        return type_primitive(TYPE_INT);

    case AST_INPUT:
        return type_primitive(TYPE_STRING);
    case AST_TYPE_CONV:
        return node->data.typeconv.target;

    case AST_FUNC_CALL:
    {
        FuncInfo *fi = symtab_lookup_func(node->data.func_call.name);
        if (fi)
            return fi->return_type;
        return type_primitive(TYPE_INT);
    }

    case AST_ARRAY_ACCESS:
        return node->data.array_access.element_type;
    case AST_ARRAY_LITERAL:
        return node->varType ? node->varType : type_primitive(TYPE_INT);
    case AST_MEMBER_ACCESS:
        return node->data.member_access.field_type;
    case AST_ENUM_ACCESS:
        return node->data.enum_access.enum_type;

    case AST_NULL:
        return type_null();

    case AST_CAST:
        return node->data.cast.target;

    case AST_ARROW_ACCESS:
        return node->data.arrow_access.field_type;
    default:
        return type_primitive(TYPE_INT);
    }
}

static bool is_lvalue(ASTNode *node)
{
    if (!node)
        return false;
    if (node->type == AST_VARIABLE || node->type == AST_ARRAY_ACCESS || node->type == AST_ARROW_ACCESS ||
        node->type == AST_ARRAY_ACCESS || (node->type == AST_UNARY && node->data.unary.op == UNARY_DEREF))
        return true;
    return false;
}

static bool check_unary_types(UnaryOp op, ASTNode *operand)
{
    Type *t = infer_type(operand);
    if (op == UNARY_DEREF)
    {
        if (!t || t->kind != TYPE_POINTER)
        {
            ERROR_AT("cannot dereference non-pointer type '%s'\n", type_to_string(t));
            parse_errors++;
            return false;
        }
        return true;
    }
    if (op == UNARY_ADDR_OF)
    {
        if (!is_lvalue(operand))
        {
            ERROR_AT("cannot take address of non-lvalue\n");
            parse_errors++;
            return false;
        }
        return true;
    }
    if (op == UNARY_NOT)
    {
        if (!type_is_primitive(t, TYPE_INT) && !type_is_primitive(t, TYPE_FLOAT) &&
            !type_is_primitive(t, TYPE_BOOL))
        {
            ERROR_AT("invalid operand type for '!': %s\n", type_to_string(t));
            parse_errors++;
            return false;
        }
    }
    else if (op == UNARY_MINUS || op == UNARY_PLUS)
    {
        if (!type_is_primitive(t, TYPE_INT) && !type_is_primitive(t, TYPE_FLOAT))
        {
            ERROR_AT("invalid operand type for unary '%c': %s\n",
                     op == UNARY_MINUS ? '-' : '+', type_to_string(t));
            parse_errors++;
            return false;
        }
    }
    else if (op == UNARY_PRE_INC || op == UNARY_PRE_DEC ||
             op == UNARY_POST_INC || op == UNARY_POST_DEC)
    {
        if (operand->type != AST_VARIABLE)
        {
            ERROR_AT("increment/decrement operand must be a variable\n");
            parse_errors++;
            return false;
        }
        if (!type_is_primitive(t, TYPE_INT) && !type_is_primitive(t, TYPE_FLOAT))
        {
            ERROR_AT("invalid operand type for ++/--: %s\n", type_to_string(t));
            parse_errors++;
            return false;
        }
    }
    return true;
}

// Returns true if a value of type `source` can be assigned to a variable of type `target`.
static bool compatible_assignment(Type *target, Type *source)
{
    if (!target || !source)
        return false;
    if (type_equal(target, source))
        return true;
    if (type_is_primitive(target, TYPE_FLOAT) && type_is_primitive(source, TYPE_INT))
        return true;
    // pointer + null
    if (target->kind == TYPE_POINTER && source->kind == TYPE_NULL)
        return true;
    // T* → void* implicit upcast
    if (target->kind == TYPE_POINTER &&
        type_is_primitive(target->as.pointer.element, TYPE_VOID) &&
        source->kind == TYPE_POINTER)
        return true;
    return false;
}

static bool valid_binary_types(Type *left, Type *right, BinaryOp op)
{
    switch (op)
    {
    case OP_ADD:
        if (type_is_primitive(left, TYPE_STRING) && type_is_primitive(right, TYPE_STRING))
            return true;
        if (left->kind == TYPE_POINTER && type_is_primitive(right, TYPE_INT))
            return true;
        if (right->kind == TYPE_POINTER && type_is_primitive(left, TYPE_INT))
            return true;
        return (type_is_primitive(left, TYPE_INT) || type_is_primitive(left, TYPE_FLOAT)) &&
               (type_is_primitive(right, TYPE_INT) || type_is_primitive(right, TYPE_FLOAT));
    case OP_MUL:
        if ((type_is_primitive(left, TYPE_STRING) && type_is_primitive(right, TYPE_INT)) ||
            (type_is_primitive(left, TYPE_INT) && type_is_primitive(right, TYPE_STRING)))
            return true;
        return (type_is_primitive(left, TYPE_INT) || type_is_primitive(left, TYPE_FLOAT)) &&
               (type_is_primitive(right, TYPE_INT) || type_is_primitive(right, TYPE_FLOAT));
    case OP_SUB:
        if (left->kind == TYPE_POINTER && type_is_primitive(right, TYPE_INT))
            return true;
        if (left->kind == TYPE_POINTER && right->kind == TYPE_POINTER && type_equal(left, right))
            return true;
        return (type_is_primitive(left, TYPE_INT) || type_is_primitive(left, TYPE_FLOAT)) &&
               (type_is_primitive(right, TYPE_INT) || type_is_primitive(right, TYPE_FLOAT));
    case OP_DIV:
    case OP_MOD:
    case OP_POW:
    case OP_FLDIV:
        return (type_is_primitive(left, TYPE_INT) || type_is_primitive(left, TYPE_FLOAT)) &&
               (type_is_primitive(right, TYPE_INT) || type_is_primitive(right, TYPE_FLOAT));
    case OP_EQ:
    case OP_NE:
        if (left->kind == TYPE_POINTER && right->kind == TYPE_POINTER)
            return true;
        if (left->kind == TYPE_POINTER && right->kind == TYPE_NULL)
            return true;
        if (left->kind == TYPE_NULL && right->kind == TYPE_POINTER)
            return true;
        if (left->kind == TYPE_NULL && right->kind == TYPE_NULL)
            return true;
        if (type_is_primitive(left, TYPE_STRING) && type_is_primitive(right, TYPE_STRING))
            return true;
        return (type_is_primitive(left, TYPE_INT) || type_is_primitive(left, TYPE_FLOAT) || type_is_primitive(left, TYPE_BOOL)) &&
               (type_is_primitive(right, TYPE_INT) || type_is_primitive(right, TYPE_FLOAT) || type_is_primitive(right, TYPE_BOOL));
    case OP_LT:
    case OP_GT:
    case OP_LE:
    case OP_GE:
        if (left->kind == TYPE_POINTER || right->kind == TYPE_POINTER)
            return false;
        return (type_is_primitive(left, TYPE_INT) || type_is_primitive(left, TYPE_FLOAT)) &&
               (type_is_primitive(right, TYPE_INT) || type_is_primitive(right, TYPE_FLOAT));
    case OP_AND:
    case OP_OR:
        return (type_is_primitive(left, TYPE_INT) || type_is_primitive(left, TYPE_FLOAT) || type_is_primitive(left, TYPE_BOOL)) &&
               (type_is_primitive(right, TYPE_INT) || type_is_primitive(right, TYPE_FLOAT) || type_is_primitive(right, TYPE_BOOL));
    case OP_ASSIGN:
        return true;
    default:
        return false;
    }
}

static bool check_binary_types(BinaryOp op, ASTNode *left, ASTNode *right)
{
    Type *ltype = infer_type(left);
    Type *rtype = infer_type(right);
    if (!valid_binary_types(ltype, rtype, op))
    {
        ERROR_AT("invalid operand types for operator: %s and %s\n",
                 type_to_string(ltype), type_to_string(rtype));
        parse_errors++;
        return false;
    }
    return true;
}

static Type *expr_type(ASTNode *node)
{
    if (!node)
        return type_primitive(TYPE_INT);
    switch (node->type)
    {
    case AST_INTEGER:
        return type_primitive(TYPE_INT);
    case AST_FLOAT:
        return type_primitive(TYPE_FLOAT);
    case AST_STRING:
        return type_primitive(TYPE_STRING);
    case AST_CHAR:
        return type_primitive(TYPE_CHAR);
    case AST_BOOL:
        return type_primitive(TYPE_BOOL);
    case AST_VARIABLE:
        return symtab_lookup_type(node->data.varName);
    case AST_INPUT:
        return type_primitive(TYPE_STRING);
    case AST_TYPE_CONV:
        return node->data.typeconv.target;
    case AST_BINARY:
    case AST_UNARY:
    case AST_ARRAY_ACCESS:
        return infer_type(node);
    case AST_MEMBER_ACCESS:
        return node->data.member_access.field_type;
    case AST_ENUM_ACCESS:
        return node->data.enum_access.enum_type;
    default:
        return infer_type(node);
    }
}

static Type *token_to_type(QTokenType type)
{
    switch (type)
    {
    case QTOKEN_TYPE_INT:
        return type_primitive(TYPE_INT);
    case QTOKEN_TYPE_FLOAT:
        return type_primitive(TYPE_FLOAT);
    case QTOKEN_TYPE_STRING:
        return type_primitive(TYPE_STRING);
    case QTOKEN_TYPE_CHAR:
        return type_primitive(TYPE_CHAR);
    case QTOKEN_TYPE_BOOL:
        return type_primitive(TYPE_BOOL);
    case QTOKEN_TYPE_VOID:
        return type_primitive(TYPE_VOID);
    default:
        return type_primitive(TYPE_INT);
    }
}

static Type *parse_type(void)
{
    Type *base = NULL;

    if (g_current.type == QTOKEN_TYPE_INT || g_current.type == QTOKEN_TYPE_FLOAT ||
        g_current.type == QTOKEN_TYPE_STRING || g_current.type == QTOKEN_TYPE_CHAR ||
        g_current.type == QTOKEN_TYPE_BOOL || g_current.type == QTOKEN_TYPE_VOID)
    {
        base = token_to_type(g_current.type);
        advance();
    }
    else if (g_current.type == QTOKEN_IDENTIFIER)
    {
        char *name = strdup(g_current.str);
        Type *t = symtab_lookup_type_name(name);
        if (!t)
        {
            ERROR_AT("unknown type '%s'\n", name);
            parse_errors++;
            free(name);
            return NULL;
        }
        base = t;
        advance();
        free(name);
    }
    else
    {
        return NULL;
    }

    while (g_current.type == QTOKEN_STAR || g_current.type == QTOKEN_POWER)
    {
        if (g_current.type == QTOKEN_POWER)
        {
            advance();
            base = type_pointer(type_pointer(base)); /* ** = two stars */
        }
        else
        {
            advance();
            base = type_pointer(base);
        }
    }

    /* Array suffix: T[N] */
    if (g_current.type == QTOKEN_LBRACKET)
    {
        advance();
        if (g_current.type != QTOKEN_INTEGER)
        {
            ERROR_AT("expected integer literal for array size\n");
            parse_errors++;
            return NULL;
        }
        int size = g_current.value;
        advance();
        if (!expect(QTOKEN_RBRACKET, "expected ']' after array size"))
            return NULL;
        base = type_array(base, size);
    }

    return base;
}

const char *token_name(QTokenType type)
{
    switch (type)
    {
    case QTOKEN_PRINT:
        return "'print'";
    case QTOKEN_LPAREN:
        return "'('";
    case QTOKEN_RPAREN:
        return "')'";
    case QTOKEN_LBRACKET:
        return "'['";
    case QTOKEN_RBRACKET:
        return "']'";
    case QTOKEN_INTEGER:
        return "integer literal";
    case QTOKEN_FLOAT:
        return "float literal";
    case QTOKEN_STRING:
        return "string literal";
    case QTOKEN_SEMICOLON:
        return "';'";
    case QTOKEN_LET:
        return "'let'";
    case QTOKEN_COLON:
        return "':'";
    case QTOKEN_EQUALS:
        return "'='";
    case QTOKEN_IDENTIFIER:
        return "identifier";
    case QTOKEN_TYPE_INT:
        return "'int'";
    case QTOKEN_TYPE_FLOAT:
        return "'float'";
    case QTOKEN_TYPE_STRING:
        return "'string'";
    case QTOKEN_TYPE_CHAR:
        return "'char'";
    case QTOKEN_TYPE_BOOL:
        return "'bool'";
    case QTOKEN_EOF:
        return "end of file";
    case QTOKEN_UNKNOWN:
        return "unknown token";
    case QTOKEN_AND:
        return "'&&'";
    case QTOKEN_OR:
        return "'||'";
    case QTOKEN_NOT:
        return "'!'";
    case QTOKEN_IF:
        return "'if'";
    case QTOKEN_ELIF:
        return "'elif'";
    case QTOKEN_ELSE:
        return "'else'";
    case QTOKEN_WHILE:
        return "'while'";
    case QTOKEN_REPEAT:
        return "'repeat'";
    case QTOKEN_UNTIL:
        return "'until'";
    case QTOKEN_INC:
        return "'++'";
    case QTOKEN_DEC:
        return "'--'";
    case QTOKEN_PLUS_EQ:
        return "'+='";
    case QTOKEN_MINUS_EQ:
        return "'-='";
    case QTOKEN_STAR_EQ:
        return "'*='";
    case QTOKEN_SLASH_EQ:
        return "'/='";
    case QTOKEN_MOD_EQ:
        return "'%%='";
    case QTOKEN_POW_EQ:
        return "'**='";
    case QTOKEN_FLDIV_EQ:
        return "'//='";
    case QTOKEN_FOR:
        return "'for'";
    case QTOKEN_BREAK:
        return "'break'";
    case QTOKEN_CONTINUE:
        return "'continue'";
    case QTOKEN_INPUT:
        return "'input'";
    case QTOKEN_TO_INT:
        return "'to_int'";
    case QTOKEN_TO_FLOAT:
        return "'to_float'";
    case QTOKEN_TO_STRING:
        return "'to_string'";
    case QTOKEN_TO_CHAR:
        return "'to_char'";
    case QTOKEN_TO_BOOL:
        return "'to_bool'";
    case QTOKEN_RETURN:
        return "'return'";
    case QTOKEN_FALLTHROUGH:
        return "'fallthrough'";
    case QTOKEN_FUNC:
        return "'func'";
    case QTOKEN_ARROW:
        return "'->'";
    case QTOKEN_TYPE_VOID:
        return "'void'";
    case QTOKEN_STRUCT:
        return "'struct'";
    case QTOKEN_DOT:
        return "'.'";
    case QTOKEN_ENUM:
        return "'enum'";
    case QTOKEN_AMP:
        return "'&'";
    case QTOKEN_NULL:
        return "'null'";
    case QTOKEN_CAST:
        return "'cast'";
    case QTOKEN_STAR:
        return "'*'";
    case QTOKEN_SLASH:
        return "'/'";
    case QTOKEN_PERCENT:
        return "'%'";
    case QTOKEN_POWER:
        return "'**'";
    case QTOKEN_FLOOR_DIV:
        return "'//'";
    default:
        return "???";
    }
}

static bool is_expression_start(QTokenType type)
{
    return type == QTOKEN_IDENTIFIER || type == QTOKEN_INTEGER ||
           type == QTOKEN_FLOAT || type == QTOKEN_STRING ||
           type == QTOKEN_CHAR || type == QTOKEN_TRUE ||
           type == QTOKEN_FALSE || type == QTOKEN_NOT ||
           type == QTOKEN_MINUS || type == QTOKEN_PLUS ||
           type == QTOKEN_INC || type == QTOKEN_DEC ||
           type == QTOKEN_INPUT ||
           type == QTOKEN_STAR || type == QTOKEN_AMP || type == QTOKEN_POWER;
}

static bool variable_in_stmt(ASTNode *stmt, const char *name)
{
    if (!stmt)
        return false;

    switch (stmt->type)
    {
    case AST_BLOCK:
        for (int i = 0; i < stmt->data.block.count; i++)
            if (variable_in_stmt(stmt->data.block.statements[i], name))
                return true;
        return false;
    case AST_EXPR_STATEMENT:
        return variable_in_expr(stmt->data.expr, name);
    case AST_IF:
        return variable_in_expr(stmt->data.ifelse.condition, name) ||
               variable_in_stmt(stmt->data.ifelse.body, name) ||
               variable_in_stmt(stmt->data.ifelse.next, name);
    case AST_WHILE:
        return variable_in_expr(stmt->data.whileloop.condition, name) ||
               variable_in_stmt(stmt->data.whileloop.body, name);
    case AST_FOR:
        return variable_in_stmt(stmt->data.forloop.body, name);
    case AST_RETURN:
        return variable_in_expr(stmt->data.return_expr, name);
    case AST_LET:
        return stmt->data.let.init && variable_in_expr(stmt->data.let.init, name);
    case AST_PRINT:
        for (int i = 0; i < stmt->data.print.count; i++)
            if (variable_in_expr(stmt->data.print.expressions[i], name))
                return true;
        return false;
    case AST_MULTI_LET:
        for (int i = 0; i < stmt->data.multilet.count; i++)
            if (variable_in_stmt(stmt->data.multilet.declarations[i], name))
                return true;
        return false;
    case AST_ASSIGN:
        return variable_in_expr(stmt->data.assign.value, name);
    default:
        return false;
    }
}

static bool variable_in_expr(ASTNode *node, const char *name)
{
    if (!node)
        return false;
    switch (node->type)
    {
    case AST_VARIABLE:
        return strcmp(node->data.varName, name) == 0;
    case AST_BINARY:
        return variable_in_expr(node->data.binary.left, name) ||
               variable_in_expr(node->data.binary.right, name);
    case AST_UNARY:
        return variable_in_expr(node->data.unary.operand, name);
    case AST_FUNC_CALL:
        for (int i = 0; i < node->data.func_call.arg_count; i++)
            if (variable_in_expr(node->data.func_call.args[i], name))
                return true;
        return false;
    case AST_MEMBER_ACCESS:
        return variable_in_expr(node->data.member_access.base, name);
    case AST_ARRAY_ACCESS:
        return variable_in_expr(node->data.array_access.array, name) || variable_in_expr(node->data.array_access.index, name);
    case AST_ENUM_ACCESS:
        return false; /* enum access references no variables */
    case AST_ARRAY_LITERAL:
        for (int i = 0; i < node->data.array_literal.count; i++)
            if (variable_in_expr(node->data.array_literal.elements[i], name))
                return true;
        return false;
    case AST_TYPE_CONV:
        return variable_in_expr(node->data.typeconv.source, name);
    case AST_INPUT:
        return node->data.prompt && variable_in_expr(node->data.prompt, name);
    default:
        return false;
    }
}

// --- Lexer interface ---
static void advance(void)
{
    g_current = get_next_token(g_source, &g_pos);

    // Compute line and column from current source position
    int line = 1, col = 1;
    for (int i = 0; i < g_pos; i++)
    {
        if (g_source[i] == '\n')
        {
            line++;
            col = 1;
        }
        else
        {
            col++;
        }
    }
    g_current.line = line;
    g_current.col = col;
}

static bool match(QTokenType type)
{
    if (g_current.type == type)
    {
        advance();
        return true;
    }
    return false;
}

// Before: static void expect(QTokenType type, const char *errmsg)
static bool expect(QTokenType type, const char *context)
{
    if (!match(type))
    {
        if (context)
            ERROR_AT("%s, but got %s\n", context, token_name(g_current.type));
        else
            ERROR_AT("expected %s, but got %s\n", token_name(type), token_name(g_current.type));
        parse_errors++;
        return false;
    }
    return true;
}

static bool check_assignment_op(BinaryOp op, ASTNode *left, ASTNode *right)
{
    // Allow variables, array elements, and struct fields on the left
    bool valid_lhs = (left->type == AST_VARIABLE) ||
                     (left->type == AST_ARRAY_ACCESS) ||
                     (left->type == AST_MEMBER_ACCESS) ||
                     (left->type == AST_ARROW_ACCESS) ||
                     (left->type == AST_UNARY && left->data.unary.op == UNARY_DEREF);
    if (!valid_lhs)
    {
        ERROR_AT("left side of assignment must be a variable, array element, struct field, or dereference\n");
        parse_errors++;
        return false;
    }

    // Use expr_type to get the type of the LHS (it handles all three cases!)
    Type *left_type = expr_type(left);
    Type *right_type = expr_type(right);

    if (op != OP_ASSIGN)
    {
        BinaryOp inner_op;
        switch (op)
        {
        case OP_ADD_ASSIGN:
            inner_op = OP_ADD;
            break;
        case OP_SUB_ASSIGN:
            inner_op = OP_SUB;
            break;
        case OP_MUL_ASSIGN:
            inner_op = OP_MUL;
            break;
        case OP_DIV_ASSIGN:
            inner_op = OP_DIV;
            break;
        case OP_MOD_ASSIGN:
            inner_op = OP_MOD;
            break;
        case OP_POW_ASSIGN:
            inner_op = OP_POW;
            break;
        case OP_FLDIV_ASSIGN:
            inner_op = OP_FLDIV;
            break;
        default:
            return false;
        }

        if (!valid_binary_types(left_type, right_type, inner_op))
        {
            ERROR_AT("invalid operand types for compound assignment\n");
            parse_errors++;
            return false;
        }
    }
    else
    {
        if (!compatible_assignment(left_type, right_type))
        {
            ERROR_AT("type mismatch in assignment - expected %s but got %s\n",
                     type_to_string(left_type), type_to_string(right_type));
            parse_errors++;
            return false;
        }
    }
    return true;
}

// ---Recursive Descent Fuctions---

// Parse statements until one of the tokens in 'terminals' (size 'n') is seen.
// The terminal token is NOT consumed.
// Returns an AST_BLOCK containing the parsed statements, or NULL on error.
static ASTNode *parse_statement_list_until(const QTokenType terminals[], int n)
{
    ASTNode *block = make_block();
    if (!block)
        return NULL;

    while (1)
    {
        // check if current token is one of the terminal tokens
        bool stop = false;
        for (int i = 0; i < n; i++)
        {
            if (g_current.type == terminals[i])
            {
                stop = true;
                break;
            }
        }
        if (stop)
            break;

        ASTNode *stmt = parse_statement();
        if (!stmt)
        {
            // error recovery? for now free block and return NULL
            free_ast(block);
            return NULL;
        }
        block_add_statement(block, stmt);
    }
    return block;
}
static ASTNode *parse_break_statement(void)
{
    advance(); // consume 'break'
    if (!expect(QTOKEN_SEMICOLON, "expected ';' after 'break'"))
        return NULL;

    if (g_breakable_depth == 0)
    {
        ERROR_AT("'break' outside of a loop or match\n");
        parse_errors++;
        return NULL;
    }

    return make_break();
}

static ASTNode *parse_continue_statement(void)
{
    advance(); // consume 'continue'
    if (!expect(QTOKEN_SEMICOLON, "expected ';' after 'continue'"))
        return NULL;

    if (g_loop_depth == 0)
    {
        ERROR_AT("'continue' outside of a loop\n");
        parse_errors++;
        return NULL;
    }

    return make_continue();
}

static ASTNode *parse_return_statement(void)
{
    if (!g_inside_function)
    {
        ERROR_AT("return statement outside of a function\n");
        parse_errors++;
        return NULL;
    }

    advance(); // consume 'return'

    ASTNode *expr = NULL;
    if (g_current.type != QTOKEN_SEMICOLON)
    {
        expr = parse_expression();
        if (!expr)
            return NULL;
    }

    if (!expect(QTOKEN_SEMICOLON, "expected ';' after return"))
    {
        free_ast(expr);
        return NULL;
    }

    if (expr && type_is_primitive(g_current_func_return_type, TYPE_VOID))
    {
        ERROR_AT("cannot return a value from a void function\n");
        parse_errors++;
        free_ast(expr);
        return NULL;
    }

    if (!expr && !type_is_primitive(g_current_func_return_type, TYPE_VOID))
    {
        ERROR_AT("expected return value in non-void function\n");
        parse_errors++;
        return NULL;
    }

    if (expr && !type_is_primitive(g_current_func_return_type, TYPE_VOID))
    {
        Type *expr_t = expr_type(expr);
        if (!compatible_assignment(g_current_func_return_type, expr_t))
        {
            ERROR_AT("return type mismatch: expected %s but got %s\n",
                     type_to_string(g_current_func_return_type),
                     type_to_string(expr_t));
            parse_errors++;
            free_ast(expr);
            return NULL;
        }
    }

    return make_return(expr);
}

static ASTNode *parse_fallthrough_statement(void)
{
    advance(); // consume 'fallthrough'
    if (!expect(QTOKEN_SEMICOLON, "expected ';' after 'fallthrough'"))
        return NULL;
    return make_fallthrough();
}

static ASTNode *parse_postfix(void)
{
    ASTNode *node = parse_primary();
    if (!node)
        return NULL;
    while (1)
    {
        if (g_current.type == QTOKEN_INC || g_current.type == QTOKEN_DEC)
        {
            UnaryOp op = (g_current.type == QTOKEN_INC) ? UNARY_POST_INC : UNARY_POST_DEC;
            advance();
            node = make_unary(op, node);
            if (!check_unary_types(op, node->data.unary.operand))
            {
                free_ast(node);
                return NULL;
            }
        }
        else if (g_current.type == QTOKEN_LPAREN && node->type == AST_VARIABLE)
        {
            // Function call
            char *fname = strdup(node->data.varName);
            free_ast(node);
            node = parse_func_call(fname);
            free(fname);
            if (!node)
                return NULL;
        }
        else if (g_current.type == QTOKEN_LBRACKET)
        {
            advance();
            ASTNode *index = parse_expression();
            if (!index)
            {
                free_ast(node);
                return NULL;
            }
            if (!expect(QTOKEN_RBRACKET, "expected ']' after index"))
            {
                free_ast(index);
                free_ast(node);
                return NULL;
            }
            Type *idx_type = expr_type(index);
            if (!type_is_primitive(idx_type, TYPE_INT))
            {
                ERROR_AT("index must be an integer, got %s\n", type_to_string(idx_type));
                parse_errors++;
                free_ast(index);
                free_ast(node);
                return NULL;
            }
            Type *elem = NULL;
            if (node->varType && node->varType->kind == TYPE_ARRAY)
            {
                elem = node->varType->as.array.element;
            }
            else if (node->varType && node->varType->kind == TYPE_POINTER)
            {
                elem = node->varType->as.pointer.element;
            }
            else
            {
                ERROR_AT("cannot index non-array/pointer\n");
                parse_errors++;
                free_ast(index);
                free_ast(node);
                return NULL;
            }
            node = make_array_access(node, index, elem);
        }
        else if (g_current.type == QTOKEN_ARROW)
        {
            advance();
            if (g_current.type != QTOKEN_IDENTIFIER)
            {
                ERROR_AT("expected field name after '->'\n");
                parse_errors++;
                free_ast(node);
                return NULL;
            }
            char *fname = strdup(g_current.str);
            advance();
            if (node->varType && node->varType->kind == TYPE_POINTER &&
                node->varType->as.pointer.element->kind == TYPE_STRUCT)
            {
                Type *st = node->varType->as.pointer.element;
                Type *ftype = type_struct_get_field(st, fname);
                if (!ftype)
                {
                    ERROR_AT("struct '%s' has no field '%s'\n", st->as.struct_def.name, fname);
                    parse_errors++;
                    free(fname);
                    free_ast(node);
                    return NULL;
                }
                node = make_arrow_access(node, fname, ftype);
            }
            else
            {
                ERROR_AT("'->' requires pointer to struct\n");
                parse_errors++;
                free(fname);
                free_ast(node);
                return NULL;
            }
            free(fname);
        }
        else if (g_current.type == QTOKEN_DOT)
        {
            advance(); // consume '.'
            if (g_current.type != QTOKEN_IDENTIFIER)
            {
                ERROR_AT("expected field or variant name after '.'\n");
                parse_errors++;
                free_ast(node);
                return NULL;
            }
            char *fname = strdup(g_current.str);
            advance();

            /* Case 1: variable of struct type -> field access */
            if (node->varType && node->varType->kind == TYPE_STRUCT)
            {
                Type *ftype = type_struct_get_field(node->varType, fname);
                if (!ftype)
                {
                    ERROR_AT("struct '%s' has no field '%s'\n",
                             node->varType->as.struct_def.name, fname);
                    parse_errors++;
                    free(fname);
                    free_ast(node);
                    return NULL;
                }
                node = make_member_access(node, fname, ftype);
            }
            /* Case 2: identifier is a type name -> Enum.Variant */
            else if (node->type == AST_VARIABLE)
            {
                Type *named_type = symtab_lookup_type_name(node->data.varName);
                if (named_type && named_type->kind == TYPE_ENUM)
                {
                    int val = type_enum_get_value(named_type, fname);
                    if (val == -1)
                    {
                        ERROR_AT("enum '%s' has no variant '%s'\n",
                                 named_type->as.enum_def.name, fname);
                        parse_errors++;
                        free(fname);
                        free_ast(node);
                        return NULL;
                    }
                    char *ename = strdup(named_type->as.enum_def.name);
                    free_ast(node); // free temporary "Color" variable node
                    node = make_enum_access(ename, fname, named_type, val);
                    free(ename);
                }
                else
                {
                    ERROR_AT("cannot access member '%s' on '%s'\n", fname, node->data.varName);
                    parse_errors++;
                    free(fname);
                    free_ast(node);
                    return NULL;
                }
            }
            else
            {
                ERROR_AT("cannot access field of non-struct/enum type\n");
                parse_errors++;
                free(fname);
                free_ast(node);
                return NULL;
            }
            free(fname);
        }
        else
        {
            break;
        }
    }

    /* Undefined variable check (only for actual variable references) */
    if (node->type == AST_VARIABLE && !symtab_has(node->data.varName))
    {
        ERROR_AT("undefined variable '%s'\n", node->data.varName);
        parse_errors++;
        free_ast(node);
        return NULL;
    }

    return node;
}

static ASTNode *parse_if_statement(void)
{
    advance(); // consume 'if'

    if (!expect(QTOKEN_LPAREN, "expected '(' after 'if'"))
        return NULL;

    ASTNode *condition = parse_expression();
    if (!condition)
        return NULL;

    if (!expect(QTOKEN_RPAREN, "expected ')' after condition"))
    {
        free_ast(condition);
        return NULL;
    }

    if (g_current.type != QTOKEN_LBRACE)
    {
        ERROR_AT("expected '{' for if body (blocks are required)\n");
        parse_errors++;
        free_ast(condition);
        return NULL;
    }

    ASTNode *body = parse_block();
    if (!body)
    {
        free_ast(condition);
        return NULL;
    }

    ASTNode *current_if = make_if(condition, body, NULL);
    ASTNode *head = current_if;

    while (g_current.type == QTOKEN_ELIF || g_current.type == QTOKEN_ELSE)
    {
        if (g_current.type == QTOKEN_ELIF)
        {
            advance(); // consume 'elif'

            if (!expect(QTOKEN_LPAREN, "expected '(' after 'elif'"))
            {
                free_ast(head);
                return NULL;
            }
            ASTNode *elif_condition = parse_expression();
            if (!elif_condition)
            {
                free_ast(head);
                return NULL;
            }
            if (!expect(QTOKEN_RPAREN, "expected ')' after elif condition"))
            {
                free_ast(elif_condition);
                free_ast(head);
                return NULL;
            }
            if (g_current.type != QTOKEN_LBRACE)
            {
                ERROR_AT("expected '{' for elif body (blocks are required)\n");
                parse_errors++;
                free_ast(elif_condition);
                free_ast(head);
                return NULL;
            }
            ASTNode *elif_body = parse_block();
            if (!elif_body)
            {
                free_ast(elif_condition);
                free_ast(head);
                return NULL;
            }

            ASTNode *elif_node = make_if(elif_condition, elif_body, NULL);
            current_if->data.ifelse.next = elif_node;
            current_if = elif_node;
        }
        else if (g_current.type == QTOKEN_ELSE)
        {
            advance(); // consume 'else'

            if (g_current.type != QTOKEN_LBRACE)
            {
                ERROR_AT("expected '{' for else body (blocks are required)\n");
                parse_errors++;
                free_ast(head);
                return NULL;
            }
            ASTNode *else_body = parse_block();
            if (!else_body)
            {
                free_ast(head);
                return NULL;
            }

            ASTNode *else_node = make_if(NULL, else_body, NULL);
            current_if->data.ifelse.next = else_node;
            break;
        }
    }

    return head;
}

static ASTNode *parse_while_statement(void)
{
    advance(); // consume 'while'

    if (!expect(QTOKEN_LPAREN, "expected '(' after 'while'"))
        return NULL;

    ASTNode *condition = parse_expression();
    if (!condition)
        return NULL;

    if (!expect(QTOKEN_RPAREN, "expected ')' after condition"))
    {
        free_ast(condition);
        return NULL;
    }

    if (g_current.type != QTOKEN_LBRACE)
    {
        ERROR_AT("expected '{' for while body (blocks are required)\n");
        parse_errors++;
        free_ast(condition);
        return NULL;
    }

    g_loop_depth++;
    g_breakable_depth++;
    ASTNode *body = parse_block();
    g_loop_depth--;
    g_breakable_depth--;

    if (!body)
    {
        free_ast(condition);
        return NULL;
    }

    return make_while(condition, body);
}

static ASTNode *parse_repeat_until_statement(void)
{
    advance(); // consume 'repeat'

    if (g_current.type != QTOKEN_LBRACE)
    {
        ERROR_AT("expected '{' for repeat body (blocks are required)\n");
        parse_errors++;
        return NULL;
    }

    g_loop_depth++;
    g_breakable_depth++;
    ASTNode *body = parse_block();
    g_loop_depth--;
    g_breakable_depth--;

    if (!body)
        return NULL;

    // Must have 'until'
    if (!expect(QTOKEN_UNTIL, "expected 'until' after repeat block"))
    {
        free_ast(body);
        return NULL;
    }

    if (!expect(QTOKEN_LPAREN, "expected '(' after 'until'"))
    {
        free_ast(body);
        return NULL;
    }

    ASTNode *condition = parse_expression();
    if (!condition)
    {
        free_ast(body);
        return NULL;
    }

    if (!expect(QTOKEN_RPAREN, "expected ')' after until condition"))
    {
        free_ast(condition);
        free_ast(body);
        return NULL;
    }

    // Optional semicolon after until for consistency
    if (!expect(QTOKEN_SEMICOLON, "expected ';' after until clause"))
    {
        free_ast(condition);
        free_ast(body);
        return NULL;
    }

    return make_repeat_until(condition, body);
}

static ASTNode *parse_unary(void)
{
    if (g_current.type == QTOKEN_STAR)
    {
        advance();
        ASTNode *operand = parse_unary();
        if (!operand)
            return NULL;
        ASTNode *node = make_unary(UNARY_DEREF, operand);
        if (!check_unary_types(UNARY_DEREF, operand))
        {
            free_ast(node);
            return NULL;
        }
        return node;
    }
    if (g_current.type == QTOKEN_POWER)
    {
        advance(); // consume '**'
        ASTNode *operand = parse_unary();
        if (!operand)
            return NULL;

        ASTNode *d1 = make_unary(UNARY_DEREF, operand);
        if (!d1)
        {
            free_ast(operand);
            return NULL;
        }
        if (!check_unary_types(UNARY_DEREF, operand))
        {
            free_ast(d1);
            return NULL;
        }

        ASTNode *d2 = make_unary(UNARY_DEREF, d1);
        if (!d2)
        {
            free_ast(d1);
            return NULL;
        }
        if (!check_unary_types(UNARY_DEREF, d1))
        {
            free_ast(d2);
            return NULL;
        }

        return d2;
    }
    if (g_current.type == QTOKEN_AMP)
    {
        advance();
        ASTNode *operand = parse_unary();
        if (!operand)
            return NULL;
        ASTNode *node = make_unary(UNARY_ADDR_OF, operand);
        if (!check_unary_types(UNARY_ADDR_OF, operand))
        {
            free_ast(node);
            return NULL;
        }
        return node;
    }
    if (g_current.type == QTOKEN_NOT)
    {
        advance();
        ASTNode *operand = parse_unary();
        if (!operand)
            return NULL;
        ASTNode *node = make_unary(UNARY_NOT, operand);
        if (!check_unary_types(UNARY_NOT, operand))
        {
            free_ast(node);
            return NULL;
        }
        return node;
    }
    if (g_current.type == QTOKEN_MINUS)
    {
        advance();
        ASTNode *operand = parse_unary();
        if (!operand)
            return NULL;
        ASTNode *node = make_unary(UNARY_MINUS, operand);
        if (!check_unary_types(UNARY_MINUS, operand))
        {
            free_ast(node);
            return NULL;
        }
        return node;
    }
    if (g_current.type == QTOKEN_PLUS)
    {
        advance();
        ASTNode *operand = parse_unary();
        if (!operand)
            return NULL;
        ASTNode *node = make_unary(UNARY_PLUS, operand);
        if (!check_unary_types(UNARY_PLUS, operand))
        {
            free_ast(node);
            return NULL;
        }
        return node;
    }
    if (g_current.type == QTOKEN_INC)
    {
        advance();
        ASTNode *operand = parse_unary(); // recursive checking
        if (!operand)
            return NULL;
        ASTNode *node = make_unary(UNARY_PRE_INC, operand);
        if (!check_unary_types(UNARY_PRE_INC, operand))
        {
            free_ast(node);
            return NULL;
        }
        return node;
    }
    if (g_current.type == QTOKEN_DEC)
    {
        advance();
        ASTNode *operand = parse_unary();
        if (!operand)
            return NULL;
        ASTNode *node = make_unary(UNARY_PRE_DEC, operand);
        if (!check_unary_types(UNARY_PRE_DEC, operand))
        {
            free_ast(node);
            return NULL;
        }
        return node;
    }
    return parse_postfix();
}

static ASTNode *parse_logical_and(void)
{
    ASTNode *node = parse_relational();
    if (!node)
        return NULL;
    while (g_current.type == QTOKEN_AND)
    {
        advance();
        ASTNode *right = parse_relational();
        if (!right)
        {
            free_ast(node);
            return NULL;
        }
        node = make_binary(OP_AND, node, right);
        // type check
        if (!check_binary_types(OP_AND, node->data.binary.left, node->data.binary.right))
        {
            free_ast(node);
            return NULL;
        }
    }
    return node;
}

static ASTNode *parse_logical_or(void)
{
    ASTNode *node = parse_logical_and();
    if (!node)
        return NULL;
    while (g_current.type == QTOKEN_OR)
    {
        advance();
        ASTNode *right = parse_logical_and();
        if (!right)
        {
            free_ast(node);
            return NULL;
        }
        node = make_binary(OP_OR, node, right);
        if (!check_binary_types(OP_OR, node->data.binary.left, node->data.binary.right))
        {
            free_ast(node);
            return NULL;
        }
    }
    return node;
}

static ASTNode *parse_array_literal(void)
{
    if (!expect(QTOKEN_LBRACE, "expected '{' to start array literal"))
        return NULL;

    ASTNode *literal = make_array_literal();
    if (g_current.type == QTOKEN_RBRACE)
    {
        advance();
        return literal;
    }

    while (1)
    {
        ASTNode *element = parse_expression();
        if (!element)
        {
            free_ast(literal);
            return NULL;
        }
        array_literal_add(literal, element);
        if (g_current.type == QTOKEN_COMMA)
            advance();
        else
            break;
    }

    if (!expect(QTOKEN_RBRACE, "expected '}' after array literal"))
    {
        free_ast(literal);
        return NULL;
    }
    return literal;
}

static ASTNode *parse_block(void)
{
    if (!expect(QTOKEN_LBRACE, "expected '{' to start block"))
        return NULL;
    symtab_push_scope();

    ASTNode *block = make_block();
    if (!block)
    {
        symtab_pop_scope();
        return NULL;
    }

    while (g_current.type != QTOKEN_RBRACE && g_current.type != QTOKEN_EOF)
    {
        ASTNode *stmt = parse_statement();
        if (!stmt)
        {
            // error recovery: skip to next '}'
            while (g_current.type != QTOKEN_RBRACE && g_current.type != QTOKEN_EOF)
                advance();
            if (g_current.type == QTOKEN_RBRACE)
                advance();
            symtab_pop_scope();
            free_ast(block);
            return NULL;
        }
        block_add_statement(block, stmt); // exactly once
    }

    if (!expect(QTOKEN_RBRACE, "expected '}' to close block"))
    {
        symtab_pop_scope();
        free_ast(block);
        return NULL;
    }

    symtab_pop_scope(); // block scope done
    return block;
}

static ASTNode *parse_primary(void)
{
    if (g_current.type == QTOKEN_NULL)
    {
        advance();
        return make_null();
    }

    if (g_current.type == QTOKEN_CAST)
    {
        advance();
        if (!expect(QTOKEN_LPAREN, "expected '(' after 'cast'"))
            return NULL;
        ASTNode *expr = parse_expression();
        if (!expr)
            return NULL;
        if (!expect(QTOKEN_COMMA, "expected ',' after cast expression"))
        {
            free_ast(expr);
            return NULL;
        }
        Type *target = parse_type();
        if (!target)
        {
            free_ast(expr);
            return NULL;
        }
        if (!expect(QTOKEN_RPAREN, "expected ')' after cast target"))
        {
            free_ast(expr);
            return NULL;
        }
        /* validate */
        Type *src = expr_type(expr);
        if (src->kind != TYPE_POINTER)
        {
            ERROR_AT("cast source must be a pointer (use &x for address-of, to_* for value conversion)\n");
            parse_errors++;
            free_ast(expr);
            return NULL;
        }
        if (target->kind != TYPE_POINTER)
        {
            ERROR_AT("cast target must be a pointer (pointer-to-value cast not supported in v1.4)\n");
            parse_errors++;
            free_ast(expr);
            return NULL;
        }
        return make_cast(expr, target);
    }
    if (g_current.type == QTOKEN_LBRACE)
    {
        return parse_array_literal();
    }
    if (g_current.type == QTOKEN_INTEGER)
    {
        int val = g_current.value;
        advance();
        return make_integer(val);
    }
    if (g_current.type == QTOKEN_FLOAT)
    {
        double val = g_current.floatValue;
        advance();
        return make_float(val);
    }
    if (g_current.type == QTOKEN_STRING)
    {
        char *str = g_current.str;
        advance();
        ASTNode *node = make_string(str);
        free(str);
        return node;
    }
    if (g_current.type == QTOKEN_CHAR)
    {
        char val = (char)g_current.value;
        advance();
        return make_char(val);
    }
    if (g_current.type == QTOKEN_TRUE)
    {
        advance();
        return make_bool(1);
    }
    if (g_current.type == QTOKEN_FALSE)
    {
        advance();
        return make_bool(0);
    }
    if (g_current.type == QTOKEN_INPUT)
    {
        advance(); // consume 'input'
        if (!expect(QTOKEN_LPAREN, "expected '(' after 'input'"))
            return NULL;

        ASTNode *prompt = NULL;
        if (g_current.type != QTOKEN_RPAREN)
        {
            prompt = parse_expression();
            if (!prompt)
                return NULL;

            // Type check: prompt must be a string
            Type *pt = expr_type(prompt);
            if (!type_is_primitive(pt, TYPE_STRING))
            {
                ERROR_AT("input prompt must be a string, got %s\n",
                         type_to_string(pt));
                parse_errors++;
                free_ast(prompt);
                return NULL;
            }
        }

        if (!expect(QTOKEN_RPAREN, "expected ')' after input"))
            return NULL;

        return make_input(prompt);
    }
    // Type conversion built‑ins
    if (g_current.type == QTOKEN_TO_INT || g_current.type == QTOKEN_TO_FLOAT ||
        g_current.type == QTOKEN_TO_STRING || g_current.type == QTOKEN_TO_CHAR ||
        g_current.type == QTOKEN_TO_BOOL)
    {
        VarType target_prim;
        switch (g_current.type)
        {
        case QTOKEN_TO_INT:
            target_prim = TYPE_INT;
            break;
        case QTOKEN_TO_FLOAT:
            target_prim = TYPE_FLOAT;
            break;
        case QTOKEN_TO_STRING:
            target_prim = TYPE_STRING;
            break;
        case QTOKEN_TO_CHAR:
            target_prim = TYPE_CHAR;
            break;
        case QTOKEN_TO_BOOL:
            target_prim = TYPE_BOOL;
            break;
        default:
            return NULL;
        }
        Type *target = type_primitive(target_prim);
        advance();

        if (!expect(QTOKEN_LPAREN, "expected '(' after conversion function"))
            return NULL;

        ASTNode *arg = parse_expression();
        if (!arg)
            return NULL;

        if (!expect(QTOKEN_RPAREN, "expected ')' after conversion argument"))
            return NULL;

        Type *arg_type = expr_type(arg);
        if (arg_type && arg_type->kind == TYPE_POINTER &&
            target_prim != TYPE_BOOL && target_prim != TYPE_STRING)
        {
            ERROR_AT("cannot convert pointer to '%s' - use cast() for pointer reinterpretation, or defer to v1.5\n",
                     type_to_string(type_primitive(target_prim)));
            parse_errors++;
            free_ast(arg);
            return NULL;
        }
        switch (target_prim)
        {
        case TYPE_INT:
            if (!type_is_primitive(arg_type, TYPE_STRING) &&
                !type_is_primitive(arg_type, TYPE_INT) &&
                !type_is_primitive(arg_type, TYPE_FLOAT) &&
                arg_type->kind != TYPE_ENUM)
            {
                WARNING_AT("to_int expects a string, number, or enum\n");
            }
            break;
        case TYPE_FLOAT:
            if (!type_is_primitive(arg_type, TYPE_STRING) &&
                !type_is_primitive(arg_type, TYPE_INT) &&
                !type_is_primitive(arg_type, TYPE_FLOAT))
            {
                WARNING_AT("to_float expects a string or number\n");
            }
            break;
        case TYPE_STRING:
            if (!type_is_primitive(arg_type, TYPE_STRING) &&
                arg_type->kind != TYPE_POINTER &&
                arg_type->kind != TYPE_NULL)
            {
                /* any type not string/pointer should warn — but in practice
                   the AST_TYPE_CONV handles int/float/bool/char via quasar_to_string
                   which is safe, so this is mostly advisory */
            }
            break;
        case TYPE_CHAR:
            if (!type_is_primitive(arg_type, TYPE_STRING) &&
                !type_is_primitive(arg_type, TYPE_INT))
            {
                WARNING_AT("to_char expects a string or integer\n");
            }
            if (arg_type && arg_type->kind == TYPE_POINTER)
            {
                ERROR_AT("to_char(pointer) not supported\n");
                parse_errors++;
                free_ast(arg);
                return NULL;
            }
            break;
        case TYPE_BOOL:
            if (!type_is_primitive(arg_type, TYPE_STRING) &&
                !type_is_primitive(arg_type, TYPE_BOOL) &&
                !type_is_primitive(arg_type, TYPE_INT) &&
                !type_is_primitive(arg_type, TYPE_FLOAT) &&
                arg_type->kind != TYPE_POINTER &&
                arg_type->kind != TYPE_NULL)
            {
                WARNING_AT("to_bool expects a string, bool, number, or pointer\n");
            }
            break;
        case TYPE_VOID:
            break;
        }

        return make_type_conv(target, arg);
    }
    if (g_current.type == QTOKEN_IDENTIFIER)
    {
        char *name = strdup(g_current.str);
        advance();
        Type *vt = symtab_lookup_type(name);
        return make_variable(name, vt);
    }
    if (g_current.type == QTOKEN_LPAREN)
    {
        advance();                          // consume '('
        ASTNode *expr = parse_expression(); // will call the new top-level
        if (!expr)
            return NULL;
        if (!expect(QTOKEN_RPAREN, "expected ')' after expression"))
        {
            free_ast(expr);
            return NULL;
        }
        return expr;
    }
    ERROR_AT("expected expression, but got %s\n", token_name(g_current.type));
    parse_errors++;
    return NULL;
}

static ASTNode *parse_print_statement(void)
{
    advance(); // consume 'print'
    if (!expect(QTOKEN_LPAREN, "expected '(' after 'print'"))
        return NULL;

    ASTNode *print_node = make_print_empty();

    // Empty print() -> just a newline
    if (g_current.type == QTOKEN_RPAREN)
    {
        advance(); // consume ')'
        if (!expect(QTOKEN_SEMICOLON, "expected ';' after print statement"))
        {
            free_ast(print_node);
            return NULL;
        }
        build_print_format(print_node);
        return print_node;
    }

    // Parse first expression
    ASTNode *expr = parse_expression();
    if (!expr)
    {
        free_ast(print_node);
        return NULL;
    }
    print_add_expression(print_node, expr);

    // Parse additional expressions separated by commas
    while (g_current.type == QTOKEN_COMMA)
    {
        advance(); // consume comma
        expr = parse_expression();
        if (!expr)
        {
            free_ast(print_node);
            return NULL;
        }
        print_add_expression(print_node, expr);
    }

    if (!expect(QTOKEN_RPAREN, "expected ')' after expression list"))
    {
        free_ast(print_node);
        return NULL;
    }

    if (!expect(QTOKEN_SEMICOLON, "expected ';' after print statement"))
    {
        free_ast(print_node);
        return NULL;
    }

    build_print_format(print_node);
    return print_node;
}

static void build_print_format(ASTNode *print_node)
{
    int n = print_node->data.print.count;
    if (n == 0)
    {
        print_node->data.print.format = strdup("\n");
        return;
    }

    size_t len = 0;
    for (int i = 0; i < n; i++)
    {
        Type *t = infer_type(print_node->data.print.expressions[i]);
        const char *spec = "%d";
        if (type_is_primitive(t, TYPE_INT))
            spec = "%d";
        else if (type_is_primitive(t, TYPE_FLOAT))
            spec = "%g";
        else if (type_is_primitive(t, TYPE_STRING))
            spec = "%s";
        else if (type_is_primitive(t, TYPE_CHAR))
            spec = "%c";
        else if (type_is_primitive(t, TYPE_BOOL))
            spec = "%s";
        len += strlen(spec);
        if (i < n - 1)
            len += 1;
    }
    len += 2;

    char *format = malloc(len + 1);
    if (!format)
        return;

    size_t pos = 0;
    for (int i = 0; i < n; i++)
    {
        Type *t = infer_type(print_node->data.print.expressions[i]);
        const char *spec = "%d";
        if (type_is_primitive(t, TYPE_INT))
            spec = "%d";
        else if (type_is_primitive(t, TYPE_FLOAT))
            spec = "%g";
        else if (type_is_primitive(t, TYPE_STRING))
            spec = "%s";
        else if (type_is_primitive(t, TYPE_CHAR))
            spec = "%c";
        else if (type_is_primitive(t, TYPE_BOOL))
            spec = "%s";
        strcpy(format + pos, spec);
        pos += strlen(spec);
        if (i < n - 1)
            format[pos++] = ' ';
    }
    format[pos++] = '\\';
    format[pos++] = 'n';
    format[pos] = '\0';

    print_node->data.print.format = format;
}

static ASTNode *parse_assignment_expression(void)
{
    ASTNode *left = parse_logical_or();
    BinaryOp op;
    bool is_assign = false;
    switch (g_current.type)
    {
    case QTOKEN_PLUS_EQ:
        op = OP_ADD_ASSIGN;
        is_assign = true;
        break;
    case QTOKEN_MINUS_EQ:
        op = OP_SUB_ASSIGN;
        is_assign = true;
        break;
    case QTOKEN_STAR_EQ:
        op = OP_MUL_ASSIGN;
        is_assign = true;
        break;
    case QTOKEN_SLASH_EQ:
        op = OP_DIV_ASSIGN;
        is_assign = true;
        break;
    case QTOKEN_MOD_EQ:
        op = OP_MOD_ASSIGN;
        is_assign = true;
        break;
    case QTOKEN_POW_EQ:
        op = OP_POW_ASSIGN;
        is_assign = true;
        break;
    case QTOKEN_FLDIV_EQ:
        op = OP_FLDIV_ASSIGN;
        is_assign = true;
        break;
    case QTOKEN_EQUALS:
        op = OP_ASSIGN;
        is_assign = true;
        break;
    default:
        break;
    }
    if (is_assign)
    {
        advance();                                      // consume the operator
        ASTNode *right = parse_assignment_expression(); // right‑associative
        ASTNode *node = make_binary(op, left, right);

        // --- type & lvalue check ---
        if (!check_assignment_op(op, left, right))
        {
            free_ast(node);
            return NULL;
        }
        return node;
    }
    return left;
}

static ASTNode *parse_match_statement(void)
{
    advance(); // consume 'match'

    if (!expect(QTOKEN_LPAREN, "expected '(' after 'match'"))
        return NULL;

    ASTNode *discriminant = parse_expression();
    if (!discriminant)
        return NULL;

    if (!expect(QTOKEN_RPAREN, "expected ')' after match expression"))
    {
        free_ast(discriminant);
        return NULL;
    }

    if (!expect(QTOKEN_LBRACE, "expected '{' to start match body"))
    {
        free_ast(discriminant);
        return NULL;
    }

    ASTNode *match_node = make_match(discriminant);
    if (!match_node)
    {
        free_ast(discriminant);
        return NULL;
    }

    // The tokens that end a case body: case, default, or }
    const QTokenType end_tokens[] = {QTOKEN_CASE, QTOKEN_DEFAULT, QTOKEN_RBRACE};

    g_breakable_depth++;
    while (g_current.type != QTOKEN_RBRACE && g_current.type != QTOKEN_EOF)
    {
        if (g_current.type == QTOKEN_CASE)
        {
            advance(); // consume 'case'

            // Parse case value – only integer or char literal for now
            ASTNode *case_value = NULL;
            if (g_current.type == QTOKEN_INTEGER || g_current.type == QTOKEN_CHAR ||
                g_current.type == QTOKEN_TRUE || g_current.type == QTOKEN_FALSE)
            {
                case_value = parse_expression(); // should parse the literal
            }
            else
            {
                ERROR_AT("case value must be an integer, char, or boolean literal\n");
                parse_errors++;
                free_ast(match_node);
                g_breakable_depth--;
                return NULL;
            }

            if (!expect(QTOKEN_COLON, "expected ':' after case value"))
            {
                free_ast(match_node);
                g_breakable_depth--;
                return NULL;
            }

            // Parse the case body (statements until next case/default/})
            ASTNode *body = parse_statement_list_until(end_tokens, 3);
            if (!body)
            {
                free_ast(match_node);
                g_breakable_depth--;
                return NULL;
            }

            match_add_case(match_node, case_value, body);
        }
        else if (g_current.type == QTOKEN_DEFAULT)
        {
            advance(); // consume 'default'

            if (!expect(QTOKEN_COLON, "expected ':' after 'default'"))
            {
                free_ast(match_node);
                g_breakable_depth--;
                return NULL;
            }

            ASTNode *body = parse_statement_list_until(end_tokens, 3);
            if (!body)
            {
                free_ast(match_node);
                g_breakable_depth--;
                return NULL;
            }

            match_add_case(match_node, NULL, body); // NULL means default
        }
        else
        {
            ERROR_AT("expected 'case' or 'default' in match body\n");
            parse_errors++;
            free_ast(match_node);
            g_breakable_depth--;
            return NULL;
        }
    }
    g_breakable_depth--;

    if (!expect(QTOKEN_RBRACE, "expected '}' to close match body"))
    {
        free_ast(match_node);
        return NULL;
    }

    return match_node;
}

static ASTNode *parse_single_let(void)
{
    if (g_current.type != QTOKEN_IDENTIFIER)
    {
        ERROR_AT("expected variable name after 'let'\n");
        parse_errors++;
        return NULL;
    }
    char *name = strdup(g_current.str);
    advance();

    if (!expect(QTOKEN_COLON, "expected ':' after variable name"))
    {
        free(name);
        return NULL;
    }

    Type *type = parse_type();
    if (!type)
    {
        ERROR_AT("expected type after ':' in let statement\n");
        parse_errors++;
        free(name);
        return NULL;
    }

    if (!expect(QTOKEN_EQUALS, "expected '=' in let statement"))
    {
        free(name);
        return NULL;
    }

    /* Array type */
    if (type->kind == TYPE_ARRAY)
    {
        ASTNode *init = parse_array_literal();
        if (!init)
        {
            free(name);
            return NULL;
        }
        if (init->data.array_literal.count > type->as.array.size)
        {
            ERROR_AT("too many initializers for array size %d\n", type->as.array.size);
            parse_errors++;
            free(name);
            free_ast(init);
            return NULL;
        }
        symtab_add(name, type);
        return make_let(name, type, init);
    }

    /* Struct type: literal or expression */
    if (type->kind == TYPE_STRUCT)
    {
        ASTNode *init;
        if (g_current.type == QTOKEN_LBRACE)
        {
            init = parse_array_literal();
            if (!init)
            {
                free(name);
                return NULL;
            }
            init->varType = type;
        }
        else
        {
            init = parse_expression();
            if (!init)
            {
                free(name);
                return NULL;
            }
        }
        Type *init_type = expr_type(init);
        if (!compatible_assignment(type, init_type))
        {
            ERROR_AT("type mismatch in 'let %s' - expected %s but got %s\n",
                     name, type_to_string(type), type_to_string(init_type));
            parse_errors++;
            free(name);
            free_ast(init);
            return NULL;
        }
        symtab_add(name, type);
        return make_let(name, type, init);
    }

    /* Primitive or pointer: expression initializer */
    ASTNode *init = parse_expression();
    if (!init)
    {
        free(name);
        return NULL;
    }
    Type *init_type = expr_type(init);
    if (!compatible_assignment(type, init_type))
    {
        ERROR_AT("type mismatch in 'let %s' - expected %s but got %s\n",
                 name, type_to_string(type), type_to_string(init_type));
        parse_errors++;
        free(name);
        free_ast(init);
        return NULL;
    }
    symtab_add(name, type);
    return make_let(name, type, init);
}

static ASTNode *parse_let_statement(void)
{
    advance(); // consume 'let'

    // Parse the first declaration
    ASTNode *first = parse_single_let();
    if (!first)
        return NULL;

    // If there's no comma, it's a simple single declaration
    if (g_current.type != QTOKEN_COMMA)
    {
        if (!expect(QTOKEN_SEMICOLON, "expected ';' after let statement"))
        {
            free_ast(first);
            return NULL;
        }
        return first; // returns a single AST_LET
    }

    // Otherwise, build an AST_MULTI_LET
    ASTNode *multilet = make_multilet();
    if (!multilet)
    {
        free_ast(first);
        return NULL;
    }
    multilet_add(multilet, first);

    while (g_current.type == QTOKEN_COMMA)
    {
        advance(); // consume ','
        ASTNode *decl = parse_single_let();
        if (!decl)
        {
            free_ast(multilet);
            return NULL;
        }
        multilet_add(multilet, decl);
    }

    if (!expect(QTOKEN_SEMICOLON, "expected ';' after let statement"))
    {
        free_ast(multilet);
        return NULL;
    }
    return multilet;
}

// Parses "let name : type = expression" without consuming the trailing semicolon.
static ASTNode *parse_let_declaration(void)
{
    if (g_current.type != QTOKEN_IDENTIFIER)
    {
        ERROR_AT("expected variable name after 'let'\n");
        parse_errors++;
        return NULL;
    }
    char *name = strdup(g_current.str);
    advance();

    if (!expect(QTOKEN_COLON, "expected ':' after variable name"))
    {
        free(name);
        return NULL;
    }

    Type *type;
    if (g_current.type == QTOKEN_TYPE_INT || g_current.type == QTOKEN_TYPE_FLOAT ||
        g_current.type == QTOKEN_TYPE_STRING || g_current.type == QTOKEN_TYPE_CHAR ||
        g_current.type == QTOKEN_TYPE_BOOL)
    {
        type = token_to_type(g_current.type);
        advance();
    }
    else
    {
        ERROR_AT("expected type after ':' in let declaration\n");
        free(name);
        return NULL;
    }

    // Array type: type[size]
    bool is_array = false;
    Type *elem_type = NULL;
    int array_size = 0;
    if (g_current.type == QTOKEN_LBRACKET)
    {
        advance();
        if (g_current.type != QTOKEN_INTEGER)
        {
            ERROR_AT("expected integer literal for array size\n");
            parse_errors++;
            free(name);
            return NULL;
        }
        array_size = g_current.value;
        advance();
        if (!expect(QTOKEN_RBRACKET, "expected ']' after array size"))
        {
            free(name);
            return NULL;
        }
        is_array = true;
        elem_type = type;
    }

    if (!expect(QTOKEN_EQUALS, "expected '=' in let declaration"))
    {
        free(name);
        return NULL;
    }

    if (is_array)
    {
        ASTNode *init = parse_array_literal();
        if (!init)
        {
            free(name);
            return NULL;
        }
        if (init->data.array_literal.count > array_size)
        {
            ERROR_AT("too many initializers for array size %d\n", array_size);
            parse_errors++;
            free(name);
            free_ast(init);
            return NULL;
        }
        Type *arr_type = type_array(elem_type, array_size);
        symtab_add(name, arr_type);
        return make_let(name, arr_type, init);
    }

    ASTNode *init = parse_expression();
    if (!init)
    {
        free(name);
        return NULL;
    }
    Type *init_type = expr_type(init);
    if (!compatible_assignment(type, init_type))
    {
        ERROR_AT("type mismatch in 'let %s' - expected %s but got %s\n",
                 name, type_to_string(type), type_to_string(init_type));
        parse_errors++;
        free(name);
        free_ast(init);
        return NULL;
    }
    symtab_add(name, type);
    return make_let(name, type, init);
}

static ASTNode *parse_for_statement(void)
{
    advance(); // consume 'for'
    if (!expect(QTOKEN_LPAREN, "expected '(' after 'for'"))
        return NULL;

    symtab_push_scope(); // loop scope

    // --- init clause (optional) ---
    ASTNode *init = NULL;
    if (g_current.type != QTOKEN_SEMICOLON)
    {
        if (g_current.type == QTOKEN_LET)
        {
            advance(); // consume 'let'
            init = parse_let_declaration();
        }
        else
        {
            init = parse_expression(); // e.g. i = 0
        }
        if (!init)
        {
            symtab_pop_scope();
            return NULL;
        }
    }
    if (!expect(QTOKEN_SEMICOLON, "expected ';' after for init"))
    {
        if (init)
            free_ast(init);
        symtab_pop_scope();
        return NULL;
    }

    // --- condition (optional) ---
    ASTNode *condition = NULL;
    if (g_current.type != QTOKEN_SEMICOLON)
    {
        condition = parse_expression();
        if (!condition)
        {
            if (init)
                free_ast(init);
            symtab_pop_scope();
            return NULL;
        }
    }
    if (!expect(QTOKEN_SEMICOLON, "expected ';' after for condition"))
    {
        if (init)
            free_ast(init);
        if (condition)
            free_ast(condition);
        symtab_pop_scope();
        return NULL;
    }

    // --- update (optional) ---
    ASTNode *update = NULL;
    if (g_current.type != QTOKEN_RPAREN)
    {
        update = parse_expression();
        if (!update)
        {
            if (init)
                free_ast(init);
            if (condition)
                free_ast(condition);
            symtab_pop_scope();
            return NULL;
        }
    }
    if (!expect(QTOKEN_RPAREN, "expected ')' after for clauses"))
    {
        if (init)
            free_ast(init);
        if (condition)
            free_ast(condition);
        if (update)
            free_ast(update);
        symtab_pop_scope();
        return NULL;
    }

    // --- body (block) ---
    if (g_current.type != QTOKEN_LBRACE)
    {
        ERROR_AT("expected '{' for for body (blocks are required)\n");
        parse_errors++;
        if (init)
            free_ast(init);
        if (condition)
            free_ast(condition);
        if (update)
            free_ast(update);
        symtab_pop_scope();
        return NULL;
    }

    g_loop_depth++;
    g_breakable_depth++;
    ASTNode *body = parse_block();
    g_loop_depth--;
    g_breakable_depth--;

    if (!body)
    {
        if (init)
            free_ast(init);
        if (condition)
            free_ast(condition);
        if (update)
            free_ast(update);
        symtab_pop_scope();
        return NULL;
    }

    symtab_pop_scope(); // end loop scope
    return make_for(init, condition, update, body);
}

static ASTNode *parse_func_def(void)
{
    advance(); // consume 'func'

    // Function name
    if (g_current.type != QTOKEN_IDENTIFIER)
    {
        ERROR_AT("expected function name after 'func'\n");
        parse_errors++;
        return NULL;
    }
    char *fname = strdup(g_current.str);
    advance();

    // (
    if (!expect(QTOKEN_LPAREN, "expected '(' after function name"))
    {
        free(fname);
        return NULL;
    }

    // Create function node early (we need it to add params)
    ASTNode *func = make_func_def(fname, TYPE_VOID, NULL);
    free(fname); // node has its own copy

    // Temporary array for symbol table
    Type **param_types = NULL;
    int param_count = 0;

    // Parameters
    if (g_current.type != QTOKEN_RPAREN)
    {
        while (1)
        {
            // param name
            if (g_current.type != QTOKEN_IDENTIFIER)
            {
                ERROR_AT("expected parameter name\n");
                parse_errors++;
                break;
            }
            char *pname = strdup(g_current.str);
            advance();

            // :
            if (!expect(QTOKEN_COLON, "expected ':' after parameter name"))
            {
                free(pname);
                break;
            }

            // parameter type
            Type *ptype = parse_type();
            if (!ptype)
            {
                ERROR_AT("expected type for parameter '%s'\n", pname);
                parse_errors++;
                free(pname);
                /* recovery: skip to comma or ')' so we don't cascade */
                while (g_current.type != QTOKEN_COMMA &&
                       g_current.type != QTOKEN_RPAREN &&
                       g_current.type != QTOKEN_EOF)
                    advance();
                if (g_current.type == QTOKEN_COMMA)
                    advance();
                continue;
            }

            // add to AST node
            func_def_add_param(func, pname, ptype);

            // record for symbol table
            param_types = realloc(param_types, (param_count + 1) * sizeof(Type *));
            param_types[param_count++] = ptype;

            free(pname);

            if (g_current.type == QTOKEN_COMMA)
                advance();
            else
                break;
        }
    }

    if (!expect(QTOKEN_RPAREN, "expected ')' after parameters"))
    {
        free_ast(func);
        free(param_types);
        return NULL;
    }

    // Return type (optional arrow)
    Type *ret_type = type_primitive(TYPE_VOID);
    if (g_current.type == QTOKEN_ARROW)
    {
        advance(); // consume ->

        Type *rt = parse_type();
        if (!rt)
        {
            ERROR_AT("expected return type after '->'\n");
            parse_errors++;
            free_ast(func);
            free(param_types);
            return NULL;
        }
        ret_type = rt;
    }
    func->data.func_def.return_type = ret_type;

    // Check for function redefinition
    if (symtab_lookup_func(func->data.func_def.name))
    {
        ERROR_AT("function '%s' redefined\n", func->data.func_def.name);
        parse_errors++;

        // Skip the function body to keep parser in sync
        if (g_current.type == QTOKEN_LBRACE)
        {
            ASTNode *dummy_body = parse_block();
            if (dummy_body)
            {
                free_ast(dummy_body);
            }
        }

        free_ast(func);
        free(param_types);
        return NULL;
    }

    // Register function BEFORE parsing body (so recursion works)
    symtab_add_func(func->data.func_def.name, ret_type, param_types, param_count);
    free(param_types);

    // Body must be a block
    if (g_current.type != QTOKEN_LBRACE)
    {
        ERROR_AT("expected '{' to start function body\n");
        parse_errors++;
        free_ast(func);
        return NULL;
    }

    // Push function scope, add parameters to it
    symtab_push_scope();
    for (int i = 0; i < func->data.func_def.param_count; i++)
    {
        symtab_add(func->data.func_def.params[i].name,
                   func->data.func_def.params[i].type);
    }

    // Parse body (parse_block pushes its own inner scope)
    g_current_func_return_type = ret_type;
    g_inside_function = true;
    ASTNode *body = parse_block();
    g_inside_function = false;
    g_current_func_return_type = TYPE_VOID;

    if (!body)
    {
        symtab_pop_scope();
        free_ast(func);
        return NULL;
    }

    // Pop function scope (body's inner scope already popped by parse_block)
    symtab_pop_scope();

    func->data.func_def.body = body;

    for (int i = 0; i < func->data.func_def.param_count; i++)
    {
        if (!variable_in_stmt(body, func->data.func_def.params[i].name))
        {
            WARNING_AT("parameter '%s' is unused\n", func->data.func_def.params[i].name);
        }
    }

    return func;
}

static ASTNode *parse_func_call(const char *name)
{
    // current token should be '('
    if (g_current.type != QTOKEN_LPAREN)
    {
        ERROR_AT("expected '(' in function call\n");
        parse_errors++;
        return NULL;
    }
    advance(); // consume '('

    ASTNode *call = make_func_call(name);

    if (g_current.type != QTOKEN_RPAREN)
    {
        while (1)
        {
            ASTNode *arg = parse_expression();
            if (!arg)
            {
                free_ast(call);
                return NULL;
            }
            func_call_add_arg(call, arg);
            if (g_current.type == QTOKEN_COMMA)
                advance();
            else
                break;
        }
    }

    if (!expect(QTOKEN_RPAREN, "expected ')' after arguments"))
    {
        free_ast(call);
        return NULL;
    }

    FuncInfo *fi = symtab_lookup_func(name);
    if (fi && fi->param_count != call->data.func_call.arg_count)
    {
        ERROR_AT("function '%s' expects %d arguments, but got %d\n",
                 name, fi->param_count, call->data.func_call.arg_count);
        parse_errors++;
        free_ast(call);
        return NULL;
    }

    return call;
}

static ASTNode *parse_statement(void)
{
    switch (g_current.type)
    {
    case QTOKEN_PRINT:
        return parse_print_statement();
    case QTOKEN_LET:
        return parse_let_statement();
    case QTOKEN_LBRACE:
        return parse_block();
    case QTOKEN_IF:
        return parse_if_statement();
    case QTOKEN_WHILE:
        return parse_while_statement();
    case QTOKEN_REPEAT:
        return parse_repeat_until_statement();
    case QTOKEN_FOR:
        return parse_for_statement();
    case QTOKEN_BREAK:
        return parse_break_statement();
    case QTOKEN_CONTINUE:
        return parse_continue_statement();
    case QTOKEN_MATCH:
        return parse_match_statement();
    case QTOKEN_RETURN:
        return parse_return_statement();
    case QTOKEN_FALLTHROUGH:
        return parse_fallthrough_statement();
    case QTOKEN_FUNC:
        return parse_func_def();
    case QTOKEN_STRUCT:
        return parse_struct_def();
    case QTOKEN_ENUM:
        return parse_enum_def();
    default: // takes care of QTOKEN_IDENTIFIER
        if (is_expression_start(g_current.type))
        {
            ASTNode *expr = parse_expression();
            if (!expr)
                return NULL;
            if (!expect(QTOKEN_SEMICOLON, "expected ';' after expression"))
            {
                free_ast(expr);
                return NULL;
            }
            return make_expr_statement(expr);
        }
        ERROR_AT("unexpected token %s at start of statement\n",
                 token_name(g_current.type));
        parse_errors++;
        return NULL;
    }
}

static ASTNode *parse_multiplicative(void)
{
    ASTNode *node = parse_unary();
    if (!node)
        return NULL;
    while (g_current.type == QTOKEN_STAR || g_current.type == QTOKEN_SLASH ||
           g_current.type == QTOKEN_PERCENT || g_current.type == QTOKEN_POWER ||
           g_current.type == QTOKEN_FLOOR_DIV)
    {
        BinaryOp op;
        switch (g_current.type)
        {
        case QTOKEN_STAR:
            op = OP_MUL;
            break;
        case QTOKEN_SLASH:
            op = OP_DIV;
            break;
        case QTOKEN_PERCENT:
            op = OP_MOD;
            break;
        case QTOKEN_POWER:
            op = OP_POW;
            break;
        case QTOKEN_FLOOR_DIV:
            op = OP_FLDIV;
            break;
        default:
            break;
        }
        advance(); // consume operator
        ASTNode *right = parse_unary();
        if (!right)
        {
            free_ast(node);
            return NULL;
        }
        node = make_binary(op, node, right);
        if (!check_binary_types(op, node->data.binary.left, node->data.binary.right))
        {
            free_ast(node);
            return NULL;
        }
    }
    return node;
}

static ASTNode *parse_additive(void)
{
    ASTNode *node = parse_multiplicative();
    if (!node)
        return NULL;
    while (g_current.type == QTOKEN_PLUS || g_current.type == QTOKEN_MINUS)
    {
        BinaryOp op = (g_current.type == QTOKEN_PLUS) ? OP_ADD : OP_SUB;
        advance();
        ASTNode *right = parse_multiplicative();
        if (!right)
        {
            free_ast(node);
            return NULL;
        }
        node = make_binary(op, node, right);
        if (!check_binary_types(op, node->data.binary.left, node->data.binary.right))
        {
            free_ast(node);
            return NULL;
        }
    }
    return node;
}

static ASTNode *parse_relational(void)
{
    ASTNode *node = parse_additive();
    if (!node)
        return NULL;
    while (g_current.type == QTOKEN_EQ_EQ || g_current.type == QTOKEN_NOT_EQ ||
           g_current.type == QTOKEN_LT || g_current.type == QTOKEN_GT ||
           g_current.type == QTOKEN_LT_EQ || g_current.type == QTOKEN_GT_EQ)
    {
        BinaryOp op;
        switch (g_current.type)
        {
        case QTOKEN_EQ_EQ:
            op = OP_EQ;
            break;
        case QTOKEN_NOT_EQ:
            op = OP_NE;
            break;
        case QTOKEN_LT:
            op = OP_LT;
            break;
        case QTOKEN_GT:
            op = OP_GT;
            break;
        case QTOKEN_LT_EQ:
            op = OP_LE;
            break;
        case QTOKEN_GT_EQ:
            op = OP_GE;
            break;
        default:
            op = OP_ADD;
            break; // unreachable
        }
        advance();
        ASTNode *right = parse_additive();
        if (!right)
        {
            free_ast(node);
            return NULL;
        }
        node = make_binary(op, node, right);
        // Type-check the binary expression
        if (!check_binary_types(op, node->data.binary.left, node->data.binary.right))
        {
            free_ast(node);
            return NULL;
        }
    }
    return node;
}

static ASTNode *parse_expression(void)
{
    return parse_assignment_expression(); // lowest precedence
}

int parser_error_count(void)
{
    return parse_errors;
}

ASTNode *parse_program(const char *source)
{
    g_source = source;
    g_pos = 0;
    advance();

    ASTNode *program = make_program();
    symtab_push_scope(); // global scope

    while (g_current.type != QTOKEN_EOF)
    {
        ASTNode *stmt = parse_statement();
        if (stmt)
        {
            // Success – add it to the program
            program_add_statement(program, stmt);
        }
        else
        {
            // Syntax error – skip to next statement
            // Go to the start of the next statement (after the next semicolon)
            // Skip tokens until a recovery point
            while (g_current.type != QTOKEN_SEMICOLON &&
                   g_current.type != QTOKEN_EOF &&
                   g_current.type != QTOKEN_PRINT &&
                   g_current.type != QTOKEN_LET &&
                   g_current.type != QTOKEN_IDENTIFIER && // identifiers can begin assignment statements
                   g_current.type != QTOKEN_FUNC &&       // functions can begin a new top-level statement
                   g_current.type != QTOKEN_STRUCT &&
                   g_current.type != QTOKEN_RBRACE) // stop at closing brace
            {
                advance();
            }
            if (g_current.type == QTOKEN_SEMICOLON)
            {
                advance();
            }
            else if (g_current.type == QTOKEN_RBRACE) // consume stray closing brace
            {
                advance();
            }
        }
    }
    return program;
}

static ASTNode *parse_struct_def(void)
{
    advance(); // consume 'struct'
    if (g_current.type != QTOKEN_IDENTIFIER)
    {
        ERROR_AT("expected struct name\n");
        parse_errors++;
        return NULL;
    }
    char *name = strdup(g_current.str);
    advance();

    // 1. Duplicate struct check
    if (symtab_lookup_type_name(name))
    {
        ERROR_AT("struct '%s' is already defined\n", name);
        parse_errors++;
        // Skip to closing brace to recover
        while (g_current.type != QTOKEN_RBRACE && g_current.type != QTOKEN_EOF)
            advance();
        if (g_current.type == QTOKEN_RBRACE)
            advance();
        free(name);
        return NULL;
    }

    if (!expect(QTOKEN_LBRACE, "expected '{'"))
    {
        free(name);
        return NULL;
    }

    Type *st = type_struct(name);
    symtab_add_type(name, st);

    while (g_current.type != QTOKEN_RBRACE && g_current.type != QTOKEN_EOF)
    {
        if (g_current.type != QTOKEN_IDENTIFIER)
        {
            ERROR_AT("expected field name\n");
            parse_errors++;
            break;
        }
        char *fname = strdup(g_current.str);
        advance();

        if (!expect(QTOKEN_COLON, "expected ':'"))
        {
            free(fname);
            break;
        }

        Type *ftype = parse_type();
        if (!ftype)
        {
            ERROR_AT("expected type for field '%s'\n", fname);
            parse_errors++;
            free(fname);
            while (g_current.type != QTOKEN_SEMICOLON &&
                   g_current.type != QTOKEN_EOF &&
                   g_current.type != QTOKEN_RBRACE)
                advance();
            if (g_current.type == QTOKEN_SEMICOLON)
                advance();
            continue;
        }

        // 2. Duplicate field check
        if (type_struct_get_field(st, fname))
        {
            ERROR_AT("duplicate field '%s' in struct '%s'\n", fname, name);
            parse_errors++;
            free(fname);
            expect(QTOKEN_SEMICOLON, "expected ';'");
            continue;
        }

        type_struct_add_field(st, fname, ftype);
        free(fname);
        expect(QTOKEN_SEMICOLON, "expected ';'");
    }
    expect(QTOKEN_RBRACE, "expected '}'");

    ASTNode *node = make_struct_def(name, st);
    free(name);
    return node;
}

static ASTNode *parse_enum_def(void)
{
    advance(); // consume 'enum'
    if (g_current.type != QTOKEN_IDENTIFIER)
    {
        ERROR_AT("expected enum name\n");
        parse_errors++;
        return NULL;
    }
    char *name = strdup(g_current.str);
    advance();

    if (symtab_lookup_type_name(name))
    {
        ERROR_AT("enum '%s' already defined\n", name);
        parse_errors++;
        while (g_current.type != QTOKEN_RBRACE && g_current.type != QTOKEN_EOF)
            advance();
        if (g_current.type == QTOKEN_RBRACE)
            advance();
        free(name);
        return NULL;
    }

    if (!expect(QTOKEN_LBRACE, "expected '{'"))
    {
        free(name);
        return NULL;
    }
    Type *et = type_enum(name);

    int current_val = 0;

    bool any_middle_explicit = false;
    bool any_middle_implicit = false;

    while (g_current.type != QTOKEN_RBRACE && g_current.type != QTOKEN_EOF)
    {
        if (g_current.type != QTOKEN_IDENTIFIER)
        {
            ERROR_AT("expected variant name\n");
            parse_errors++;
            break;
        }
        char *vname = strdup(g_current.str);
        advance();

        // Duplicate variant check
        if (type_enum_get_value(et, vname) != -1)
        {
            ERROR_AT("duplicate variant '%s' in enum '%s'\n", vname, name);
            parse_errors++;
            free(vname);
            // skip to comma or brace
            while (g_current.type != QTOKEN_COMMA && g_current.type != QTOKEN_RBRACE && g_current.type != QTOKEN_EOF)
                advance();
            if (g_current.type == QTOKEN_COMMA)
                advance();
            continue;
        }

        bool is_explicit = false;
        if (g_current.type == QTOKEN_EQUALS)
        {
            is_explicit = true;
            advance();
            if (g_current.type != QTOKEN_INTEGER)
            {
                ERROR_AT("expected integer value\n");
                parse_errors++;
                free(vname);
                break;
            }
            current_val = g_current.value;
            advance();
        }

        // Strict rule: if any middle variant is explicit, all middle must be explicit (and vice versa)
        if (et->as.enum_def.variant_count > 0)
        {
            if (is_explicit)
            {
                any_middle_explicit = true;
                if (any_middle_implicit)
                {
                    ERROR_AT("enum '%s': cannot mix explicit and implicit values after the first variant\n", name);
                    parse_errors++;
                }
            }
            else
            {
                any_middle_implicit = true;
                if (any_middle_explicit)
                {
                    ERROR_AT("enum '%s': cannot mix explicit and implicit values after the first variant\n", name);
                    parse_errors++;
                }
            }
        }

        type_enum_add_variant(et, vname, current_val);
        free(vname);
        current_val++;

        if (g_current.type == QTOKEN_COMMA)
            advance();
    }

    expect(QTOKEN_RBRACE, "expected '}'");
    symtab_add_type(name, et);
    ASTNode *node = make_enum_def(name, et);
    free(name);
    return node;
}