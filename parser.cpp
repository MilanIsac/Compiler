#include "parser.h"

#include <iostream>
#include <utility>

// ============================================================
// Constructor
// ============================================================

Parser::Parser(std::vector<Token> tokens)
    : tokens(std::move(tokens)),
      pos(0),
      anonymousTypeCounter(0),
      topLevel(false),
      pendingExtern(false)
{
}

// ============================================================
// Helpers
// ============================================================

Token Parser::peek() const
{
    if (pos >= tokens.size())
    {
        return {TokenType::UNKNOWN, "", -1};
    }
    return tokens[pos];
}

Token Parser::peekNext() const
{
    if (pos + 1 >= tokens.size())
    {
        return {TokenType::UNKNOWN, "", -1};
    }
    return tokens[pos + 1];
}

Token Parser::advance()
{
    if (pos >= tokens.size())
    {
        return {TokenType::UNKNOWN, "", -1};
    }
    return tokens[pos++];
}

bool Parser::check(const std::string& value) const
{
    if (pos >= tokens.size())
        return false;

    return tokens[pos].value == value;
}

bool Parser::checkType(TokenType type) const
{
    if (pos >= tokens.size())
        return false;

    return tokens[pos].type == type;
}

bool Parser::match(const std::string& value)
{
    if (check(value))
    {
        advance();
        return true;
    }
    return false;
}

bool Parser::matchType(TokenType type, Token& outToken)
{
    if (checkType(type))
    {
        outToken = advance();
        return true;
    }
    return false;
}

// ============================================================
// Primary expression
// primary: NUMBER | STRING | IDENTIFIER | '(' expression ')'
// ============================================================

ASTNode* Parser::primary()
{
    Token t = peek();

    ASTNode* node = nullptr;

    // ============================================================
    // NUMBER
    // ============================================================

    if (t.type == TokenType::NUMBER)
    {
        advance();
        return new ASTNode(NodeType::NUMBER, t.value);
    }

    // ============================================================
    // STRING
    // ============================================================

    if (t.type == TokenType::STRING)
    {
        advance();

        std::string value = t.value;

        // Adjacent string literals are concatenated:
        //     "hello, " "world"
        while (peek().type == TokenType::STRING)
        {
            value += advance().value;
        }

        return new ASTNode(NodeType::STRING_LITERAL, value);
    }

    // ============================================================
    // BOOLEAN LITERAL
    // ============================================================

    if (t.type == TokenType::KEYWORD && (t.value == "true" || t.value == "false"))
    {
        advance();
        return new ASTNode(NodeType::BOOL_LITERAL, t.value);
    }

    // ============================================================
    // IDENTIFIER
    // ============================================================

    if (t.type == TokenType::IDENTIFIER)
    {
        advance();
        node = new ASTNode(NodeType::IDENTIFIER, t.value);
    }

    // ============================================================
    // Parenthesized expression / cast operand
    // ============================================================

    else if (match("("))
    {
        node = expression();

        if (!match(")"))
        {
            std::cerr
                << "Parser error [line "
                << t.line
                << "]: expected ')' after expression\n";
        }
    }
    else
    {
        std::cerr
            << "Parser error [line "
            << t.line
            << "]: unexpected token in primary: '"
            << t.value
            << "'\n";

        advance();
        return nullptr;
    }

    // ============================================================
    // Postfix operators
    //
    //   f(...)          function call
    //   a[...][...]     array access (one or more dimensions)
    //   s.member        struct/union member access
    //   p->member       struct/union member access through pointer
    //   x++ / x--       postfix increment/decrement
    // ============================================================

    while (node)
    {
        // --------------------------------------------------------
        // Function call
        // --------------------------------------------------------
        if (check("("))
        {
            advance(); // '('

            ASTNode* call = nullptr;

            if (node->type == NodeType::IDENTIFIER)
            {
                call = new ASTNode(NodeType::CALL, node->value);
                freeAST(node);
            }
            else
            {
                call = new ASTNode(NodeType::CALL, "");
                call->left = node;
            }

            if (!check(")"))
            {
                while (true)
                {
                    ASTNode* argument = assignmentExpression();

                    if (!argument)
                    {
                        freeAST(call);
                        return nullptr;
                    }

                    call->children.push_back(argument);

                    if (match(","))
                    {
                        continue;
                    }

                    break;
                }
            }

            if (!match(")"))
            {
                std::cerr
                    << "Parser error [line "
                    << t.line
                    << "]: expected ')' after function arguments\n";

                freeAST(call);
                return nullptr;
            }

            node = call;
            continue;
        }

        // --------------------------------------------------------
        // Array access (possibly multiple dimensions)
        // --------------------------------------------------------
        if (check("["))
        {
            std::vector<ASTNode*> indices;

            while (match("["))
            {
                ASTNode* index = expression();

                if (!match("]"))
                {
                    std::cerr
                        << "Parser error [line "
                        << t.line
                        << "]: expected ']' after array index\n";
                }

                indices.push_back(index);
            }

            ASTNode* access = nullptr;

            if (node->type == NodeType::IDENTIFIER)
            {
                access = new ASTNode(NodeType::ARRAY_ACCESS, node->value);
                freeAST(node);
            }
            else
            {
                access = new ASTNode(NodeType::ARRAY_ACCESS, "");
                access->third = node;
            }

            if (!indices.empty())
            {
                access->left = indices[0];

                // indices[0] is owned through access->left.
                for (size_t i = 1; i < indices.size(); ++i)
                {
                    access->children.push_back(indices[i]);
                }
            }

            node = access;
            continue;
        }

        // --------------------------------------------------------
        // Struct / union member access
        // --------------------------------------------------------
        if (check(".") || check("->"))
        {
            bool throughPointer = check("->");
            advance(); // '.' or '->'

            if (peek().type != TokenType::IDENTIFIER)
            {
                std::cerr
                    << "Parser error [line "
                    << t.line
                    << "]: expected member name after '"
                    << (throughPointer ? "->" : ".")
                    << "'\n";

                freeAST(node);
                return nullptr;
            }

            std::string memberName = advance().value;

            ASTNode* member = new ASTNode(
                throughPointer ? NodeType::PTR_MEMBER_ACCESS
                               : NodeType::MEMBER_ACCESS,
                memberName);

            member->left = node;
            node = member;
            continue;
        }

        // --------------------------------------------------------
        // Postfix increment / decrement
        // --------------------------------------------------------
        if ((check("++") || check("--")) &&
            node->type == NodeType::IDENTIFIER)
        {
            std::string op = advance().value;

            std::string mathOp = (op == "++") ? "+" : "-";

            ASTNode* binOp =
                new ASTNode(NodeType::BINARY_OP, mathOp);

            binOp->left =
                new ASTNode(NodeType::IDENTIFIER, node->value);

            binOp->right =
                new ASTNode(NodeType::NUMBER, "1");

            ASTNode* assign =
                new ASTNode(NodeType::ASSIGN, "=");

            assign->left = node;

            assign->right = binOp;

            return assign;
        }

        break;
    }

    return node;
}

// ============================================================
// Unary expression
// unary: ('+' | '-' | '!' | '~' | '++' | '--') unary | primary
// ============================================================

ASTNode* Parser::unary()
{
    Token t = peek();

    // ============================================================
    // sizeof(type) / sizeof expression
    // ============================================================

    if (t.type == TokenType::KEYWORD && t.value == "sizeof")
    {
        advance(); // 'sizeof'

        ASTNode* node = new ASTNode(NodeType::SIZEOF, "sizeof");

        if (match("("))
        {
            if (isTypeStart(peek()))
            {
                node->value = parseTypeSpec();
                node->inferredType = node->value;
            }
            else
            {
                node->left = expression();
            }

            if (!match(")"))
            {
                std::cerr
                    << "Parser error [line "
                    << t.line
                    << "]: expected ')' after sizeof operand\n";
            }
        }
        else
        {
            node->left = unary();
        }

        return node;
    }

    // ============================================================
    // Cast expression: (type) expression
    // ============================================================

    if (check("(") &&
        pos + 1 < tokens.size() &&
        isTypeStart(tokens[pos + 1]))
    {
        advance(); // '('

        std::string targetType = parseTypeSpec();

        if (!match(")"))
        {
            std::cerr
                << "Parser error [line "
                << t.line
                << "]: expected ')' after cast type\n";
        }

        ASTNode* operand = unary();

        ASTNode* cast = new ASTNode(NodeType::CAST, targetType);
        cast->left = operand;
        cast->inferredType = targetType;

        return cast;
    }

    if (match("+"))
    {
        return unary();
    }

    if (match("-"))
    {
        ASTNode* right = unary();
        ASTNode* neg = new ASTNode(NodeType::BINARY_OP, "-");
        neg->left = new ASTNode(NodeType::NUMBER, "0");
        neg->right = right;
        return neg;
    }

    if (match("!"))
    {
        ASTNode* right = unary();
        ASTNode* node = new ASTNode(NodeType::LOGICAL_NOT, "!");
        node->left = right;
        return node;
    }

    if (match("~"))
    {
        ASTNode* right = unary();
        ASTNode* node = new ASTNode(NodeType::BINARY_OP, "^");
        node->left = right;
        node->right = new ASTNode(NodeType::NUMBER, "-1");
        return node;
    }

    if (match("&"))
    {
        ASTNode* right = unary();
        ASTNode* node = new ASTNode(NodeType::ADDRESS_OF, "&");
        node->left = right;
        return node;
    }

    if (match("*"))
    {
        ASTNode* right = unary();
        ASTNode* node = new ASTNode(NodeType::DEREFERENCE, "*");
        node->left = right;
        return node;
    }

    if (match("++"))
    {
        ASTNode* right = unary();
        if (right && right->type == NodeType::IDENTIFIER)
        {
            ASTNode* binOp = new ASTNode(NodeType::BINARY_OP, "+");
            binOp->left = new ASTNode(NodeType::IDENTIFIER, right->value);
            binOp->right = new ASTNode(NodeType::NUMBER, "1");

            ASTNode* assign = new ASTNode(NodeType::ASSIGN, "=");
            assign->left = right;
            assign->right = binOp;
            return assign;
        }
        return right;
    }

    if (match("--"))
    {
        ASTNode* right = unary();
        if (right && right->type == NodeType::IDENTIFIER)
        {
            ASTNode* binOp = new ASTNode(NodeType::BINARY_OP, "-");
            binOp->left = new ASTNode(NodeType::IDENTIFIER, right->value);
            binOp->right = new ASTNode(NodeType::NUMBER, "1");

            ASTNode* assign = new ASTNode(NodeType::ASSIGN, "=");
            assign->left = right;
            assign->right = binOp;
            return assign;
        }
        return right;
    }

    return primary();
}

// ============================================================
// Multiplicative
// multiplicative: unary (('*' | '/' | '%') unary)*
// ============================================================

ASTNode* Parser::multiplicative()
{
    ASTNode* node = unary();

    while (check("*") || check("/") || check("%"))
    {
        std::string op = advance().value;
        ASTNode* right = unary();

        ASTNode* parent = new ASTNode(NodeType::BINARY_OP, op);
        parent->left = node;
        parent->right = right;
        node = parent;
    }

    return node;
}

// ============================================================
// Additive
// additive: multiplicative (('+' | '-') multiplicative)*
// ============================================================

ASTNode* Parser::additive()
{
    ASTNode* node = multiplicative();

    while (check("+") || check("-"))
    {
        std::string op = advance().value;
        ASTNode* right = multiplicative();

        ASTNode* parent = new ASTNode(NodeType::BINARY_OP, op);
        parent->left = node;
        parent->right = right;
        node = parent;
    }

    return node;
}

// ============================================================
// Shift
// shift: additive (('<<' | '>>') additive)*
// ============================================================

ASTNode* Parser::shift()
{
    ASTNode* node = additive();

    while (check("<<") || check(">>"))
    {
        std::string op = advance().value;
        ASTNode* right = additive();

        ASTNode* parent = new ASTNode(NodeType::BINARY_OP, op);
        parent->left = node;
        parent->right = right;
        node = parent;
    }

    return node;
}

// ============================================================
// Comparison
// comparison: shift (('<' | '<=' | '>' | '>=') shift)*
// ============================================================

ASTNode* Parser::comparison()
{
    ASTNode* node = shift();

    while (check("<") || check("<=") || check(">") || check(">="))
    {
        std::string op = advance().value;
        ASTNode* right = shift();

        ASTNode* parent = new ASTNode(NodeType::COMPARISON, op);
        parent->left = node;
        parent->right = right;
        node = parent;
    }

    return node;
}

// ============================================================
// Equality
// equality: comparison (('==' | '!=') comparison)*
// ============================================================

ASTNode* Parser::equality()
{
    ASTNode* node = comparison();

    while (check("==") || check("!="))
    {
        std::string op = advance().value;
        ASTNode* right = comparison();

        ASTNode* parent = new ASTNode(NodeType::COMPARISON, op);
        parent->left = node;
        parent->right = right;
        node = parent;
    }

    return node;
}

// ============================================================
// Bitwise AND
// bitwiseAnd: equality ('&' equality)*
// ============================================================

ASTNode* Parser::bitwiseAnd()
{
    ASTNode* node = equality();

    while (check("&"))
    {
        advance();
        ASTNode* right = equality();

        ASTNode* parent = new ASTNode(NodeType::BINARY_OP, "&");
        parent->left = node;
        parent->right = right;
        node = parent;
    }

    return node;
}

// ============================================================
// Bitwise XOR
// bitwiseXor: bitwiseAnd ('^' bitwiseAnd)*
// ============================================================

ASTNode* Parser::bitwiseXor()
{
    ASTNode* node = bitwiseAnd();

    while (check("^"))
    {
        advance();
        ASTNode* right = bitwiseAnd();

        ASTNode* parent = new ASTNode(NodeType::BINARY_OP, "^");
        parent->left = node;
        parent->right = right;
        node = parent;
    }

    return node;
}

// ============================================================
// Bitwise OR
// bitwiseOr: bitwiseXor ('|' bitwiseXor)*
// ============================================================

ASTNode* Parser::bitwiseOr()
{
    ASTNode* node = bitwiseXor();

    while (check("|"))
    {
        advance();
        ASTNode* right = bitwiseXor();

        ASTNode* parent = new ASTNode(NodeType::BINARY_OP, "|");
        parent->left = node;
        parent->right = right;
        node = parent;
    }

    return node;
}

// ============================================================
// Logical AND
// logicalAnd: bitwiseOr ('&&' bitwiseOr)*
// ============================================================

ASTNode* Parser::logicalAnd()
{
    ASTNode* node = bitwiseOr();

    while (check("&&"))
    {
        advance();
        ASTNode* right = bitwiseOr();

        ASTNode* parent = new ASTNode(NodeType::LOGICAL_AND, "&&");
        parent->left = node;
        parent->right = right;
        node = parent;
    }

    return node;
}

// ============================================================
// Logical OR
// logicalOr: logicalAnd ('||' logicalAnd)*
// ============================================================

ASTNode* Parser::logicalOr()
{
    ASTNode* node = logicalAnd();

    while (check("||"))
    {
        advance();
        ASTNode* right = logicalAnd();

        ASTNode* parent = new ASTNode(NodeType::LOGICAL_OR, "||");
        parent->left = node;
        parent->right = right;
        node = parent;
    }

    return node;
}

// ============================================================
// Conditional (ternary) expression
//
// conditional: logicalOr ('?' expression ':' conditional)?
//
// The true branch is a full expression (a comma is allowed),
// while the false branch is another conditional expression, so
// '?:' is right-associative.
// ============================================================

ASTNode* Parser::conditional()
{
    ASTNode* condition = logicalOr();

    if (!condition)
    {
        return nullptr;
    }

    if (match("?"))
    {
        ASTNode* trueBranch = expression();

        if (!match(":"))
        {
            std::cerr
                << "Parser error: expected ':' in conditional expression\n";
        }

        ASTNode* falseBranch = conditional();

        ASTNode* node = new ASTNode(NodeType::TERNARY, "?:");

        node->left = condition;
        node->right = trueBranch;
        node->third = falseBranch;

        return node;
    }

    return condition;
}

// ============================================================
// Assignment expression
//
// assignment: conditional
//           | unary '=' assignment
//           | unary '+=' assignment
//           | ...
//
// Assignment is right-associative: a = b = c.
// ============================================================

ASTNode* Parser::assignmentExpression()
{
    ASTNode* left = conditional();

    if (!left)
    {
        return nullptr;
    }

    // --------------------------------------------------------
    // Simple assignment:  lvalue = assignment
    // --------------------------------------------------------
    if (match("="))
    {
        ASTNode* rhs = assignmentExpression();

        ASTNode* assign = new ASTNode(NodeType::ASSIGN, "=");
        assign->left = left;
        assign->right = rhs;

        return assign;
    }

    // --------------------------------------------------------
    // Compound assignment:  lvalue += assignment
    // --------------------------------------------------------
    if (check("+=") || check("-=") ||
        check("*=") || check("/=") ||
        check("%="))
    {
        std::string opStr = advance().value;
        char mathOp = opStr[0];

        ASTNode* rhs = assignmentExpression();

        ASTNode* binOp = new ASTNode(
            NodeType::BINARY_OP,
            std::string(1, mathOp));

        binOp->left = cloneAST(left);
        binOp->right = rhs;

        ASTNode* assign = new ASTNode(NodeType::ASSIGN, "=");
        assign->left = left;
        assign->right = binOp;

        return assign;
    }

    // --------------------------------------------------------
    // Postfix increment / decrement on an arbitrary lvalue:
    //     a[i]++
    //     p->x--
    //     (*p)++
    // --------------------------------------------------------
    if (check("++") || check("--"))
    {
        std::string incOp = advance().value;
        std::string mathOp = (incOp == "++") ? "+" : "-";

        ASTNode* binOp = new ASTNode(NodeType::BINARY_OP, mathOp);
        binOp->left = cloneAST(left);
        binOp->right = new ASTNode(NodeType::NUMBER, "1");

        ASTNode* assign = new ASTNode(NodeType::ASSIGN, "=");
        assign->left = left;
        assign->right = binOp;

        return assign;
    }

    return left;
}

// ============================================================
// Expression
//
// expression: assignment (',' assignment)*
// ============================================================

ASTNode* Parser::expression()
{
    ASTNode* node = assignmentExpression();

    while (match(","))
    {
        ASTNode* right = assignmentExpression();

        ASTNode* comma = new ASTNode(NodeType::COMMA, ",");
        comma->left = node;
        comma->right = right;

        node = comma;
    }

    return node;
}

// ============================================================
// Variable declaration
// varDeclaration: type IDENTIFIER ('=' expression)? ';'
// ============================================================

ASTNode* Parser::parseInitializer()
{
    if (!match("{"))
    {
        return assignmentExpression();
    }

    ASTNode* list = new ASTNode(NodeType::INIT_LIST, "INIT_LIST");

    while (!check("}") &&
           !(peek().type == TokenType::UNKNOWN && peek().value.empty()))
    {
        if (check("{"))
        {
            list->children.push_back(parseInitializer());
        }
        else
        {
            list->children.push_back(assignmentExpression());
        }

        if (!match(","))
        {
            break;
        }
    }

    if (!match("}"))
    {
        std::cerr << "Parser error: expected '}' at end of initializer list\n";
    }

    return list;
}

ASTNode* Parser::varDeclaration()
{
    bool declarationExtern = pendingExtern;
    pendingExtern = false;

    std::string fullType = parseTypeSpec();

    // --------------------------------------------------------
    // Function pointer:
    //
    //     int (*fp)(int, int) = add;
    //     void (*callback)(int);
    // --------------------------------------------------------
    if (check("(") && pos + 1 < tokens.size() && tokens[pos + 1].value == "*")
    {
        advance(); // '('
        advance(); // '*'

        if (peek().type != TokenType::IDENTIFIER)
        {
            std::cerr << "Parser error: expected function pointer name\n";
            return nullptr;
        }

        std::string fpName = advance().value;

        match(")"); // ')'

        if (match("("))
        {
            int depth = 1;

            while (depth > 0 &&
                   !(peek().type == TokenType::UNKNOWN && peek().value.empty()))
            {
                if (check("("))
                {
                    ++depth;
                }
                else if (check(")"))
                {
                    --depth;
                }

                advance();
            }
        }

        ASTNode* rhs = nullptr;

        if (match("="))
        {
            if (check("{"))
            {
                rhs = parseInitializer();
            }
            else
            {
                rhs = assignmentExpression();
            }
        }

        match(";");

        ASTNode* decl = new ASTNode(NodeType::VAR_DECL, fullType + "(*)");
        decl->left = new ASTNode(NodeType::IDENTIFIER, fpName);
        decl->right = rhs;
        decl->isGlobal = topLevel;
        decl->isExtern = declarationExtern;
        return decl;
    }

    Token idTok = peek();

    if (idTok.type != TokenType::IDENTIFIER)
    {
        std::cerr
            << "Parser error [line "
            << idTok.line
            << "]: expected identifier after type '"
            << fullType
            << "'\n";
        return nullptr;
    }

    advance();

    // --------------------------------------------------------
    // Array declaration:
    //
    //     int arr[5];
    //     int matrix[2][3];
    //     int values[3] = {1, 2, 3};
    //     int inferred[] = {1, 2, 3};
    // --------------------------------------------------------
    if (match("["))
    {
        std::vector<ASTNode*> dims;
        std::vector<int> dimensionSizes;

        do
        {
            Token sizeTok = peek();
            int dimension = 0;

            if (sizeTok.type == TokenType::NUMBER)
            {
                advance();
                dimension = std::stoi(sizeTok.value);
            }
            else if (!check("]"))
            {
                std::cerr
                    << "Parser error [line "
                    << sizeTok.line
                    << "]: array size must be an integer constant\n";
                return nullptr;
            }

            if (!match("]"))
            {
                std::cerr
                    << "Parser error [line "
                    << sizeTok.line
                    << "]: expected ']' after array size\n";
            }

            dims.push_back(new ASTNode(NodeType::NUMBER, std::to_string(dimension)));
            dimensionSizes.push_back(dimension);
        } while (match("["));

        ASTNode* initList = nullptr;

        if (match("="))
        {
            if (check("{"))
            {
                initList = parseInitializer();
            }
            else
            {
                initList = new ASTNode(NodeType::INIT_LIST, "INIT_LIST");
                initList->children.push_back(assignmentExpression());
            }
        }

        match(";");

        ASTNode* decl = new ASTNode(NodeType::ARRAY_DECL, fullType);
        decl->left = new ASTNode(NodeType::IDENTIFIER, idTok.value);
        decl->right = dims[0];
        decl->third = initList;
        decl->dims = dimensionSizes;
        decl->isGlobal = topLevel;
        decl->isExtern = declarationExtern;

        // dims[0] is already owned through decl->right; the
        // remaining dimensions are stored in children.
        for (size_t i = 1; i < dims.size(); ++i)
        {
            decl->children.push_back(dims[i]);
        }

        return decl;
    }

    // --------------------------------------------------------
    // Normal scalar / struct / union declaration
    // --------------------------------------------------------
    ASTNode* rhs = nullptr;
    ASTNode* initList = nullptr;

    if (match("="))
    {
        if (check("{"))
        {
            initList = parseInitializer();
        }
        else
        {
            rhs = assignmentExpression();
        }
    }

    match(";");

    ASTNode* decl =
        new ASTNode(NodeType::VAR_DECL, fullType);

    decl->left =
        new ASTNode(NodeType::IDENTIFIER, idTok.value);

    decl->right = rhs;
    decl->third = initList;
    decl->isGlobal = topLevel;
    decl->isExtern = declarationExtern;

    return decl;
}

// ============================================================
// Assignment / Expression statement
// ============================================================

ASTNode* Parser::assignmentOrExpr()
{
    // Parse the left-hand side (also works for *p, a[i],
    // matrix[i][j], s.member and p->member).
    ASTNode* left = expression();

    if (!left)
    {
        match(";");
        return nullptr;
    }

    // --------------------------------------------------------
    // Simple assignment:  lvalue = expression;
    // --------------------------------------------------------
    if (match("="))
    {
        ASTNode* rhs = expression();
        match(";");

        ASTNode* assign = new ASTNode(NodeType::ASSIGN, "=");
        assign->left = left;
        assign->right = rhs;

        return assign;
    }

    // --------------------------------------------------------
    // Compound assignment:  lvalue += expression;
    // --------------------------------------------------------
    if (check("+=") || check("-=") ||
        check("*=") || check("/=") ||
        check("%="))
    {
        std::string opStr = advance().value;
        char mathOp = opStr[0];

        ASTNode* rhs = expression();
        match(";");

        ASTNode* binOp = new ASTNode(
            NodeType::BINARY_OP,
            std::string(1, mathOp));

        binOp->left = cloneAST(left);
        binOp->right = rhs;

        ASTNode* assign = new ASTNode(NodeType::ASSIGN, "=");
        assign->left = left;
        assign->right = binOp;

        return assign;
    }

    // --------------------------------------------------------
    // Postfix ++ / -- as a statement.
    //
    // (Identifier x++ is already folded in primary(), but this
    // also covers a[i]++, p->x++ and *p++.)
    // --------------------------------------------------------
    if (check("++") || check("--"))
    {
        std::string incOp = advance().value;
        match(";");

        std::string mathOp = (incOp == "++") ? "+" : "-";

        ASTNode* binOp = new ASTNode(NodeType::BINARY_OP, mathOp);
        binOp->left = cloneAST(left);
        binOp->right = new ASTNode(NodeType::NUMBER, "1");

        ASTNode* assign = new ASTNode(NodeType::ASSIGN, "=");
        assign->left = left;
        assign->right = binOp;

        return assign;
    }

    match(";");

    return left;
}

// ============================================================
// Return statement
// ============================================================

ASTNode* Parser::parseReturn()
{
    Token retTok = advance(); // Consume 'return'

    ASTNode* retVal = nullptr;
    if (!check(";") && !check("}"))
    {
        retVal = expression();
    }

    match(";");

    ASTNode* node = new ASTNode(NodeType::RETURN, "RETURN");
    node->left = retVal;
    return node;
}

// ============================================================
// Block
// ============================================================

ASTNode* Parser::parseBlock()
{
    if (!match("{"))
    {
        std::cerr << "Parser error: expected '{'\n";
        return nullptr;
    }

    ASTNode* block = new ASTNode(NodeType::BLOCK, "BLOCK");

    // Declarations inside a block are local variables, never
    // file-scope globals.
    bool previousTopLevel = topLevel;
    topLevel = false;

    while (pos < tokens.size() && !check("}"))
    {
        ASTNode* node = statement();
        if (node)
        {
            block->children.push_back(node);
        }
    }

    if (!match("}"))
    {
        std::cerr << "Parser error: expected '}'\n";
    }

    topLevel = previousTopLevel;

    return block;
}

// ============================================================
// If statement
// ============================================================

ASTNode* Parser::parseIf()
{
    advance(); // Consume 'if'

    if (!match("("))
    {
        std::cerr << "Parser error: expected '(' after if\n";
        return nullptr;
    }

    ASTNode* condition = expression();

    if (!match(")"))
    {
        std::cerr << "Parser error: expected ')' after if condition\n";
    }

    ASTNode* thenBranch = nullptr;
    if (check("{"))
    {
        thenBranch = parseBlock();
    }
    else
    {
        thenBranch = statement();
    }

    ASTNode* elseBranch = nullptr;
    if (check("else"))
    {
        advance(); // Consume 'else'

        if (check("{"))
        {
            elseBranch = parseBlock();
        }
        else
        {
            elseBranch = statement();
        }
    }

    ASTNode* node = new ASTNode(NodeType::IF, "IF");
    node->left = condition;
    node->right = thenBranch;
    node->third = elseBranch;
    return node;
}

// ============================================================
// While statement
// ============================================================

ASTNode* Parser::parseWhile()
{
    advance(); // Consume 'while'

    if (!match("("))
    {
        std::cerr << "Parser error: expected '(' after while\n";
        return nullptr;
    }

    ASTNode* condition = expression();

    if (!match(")"))
    {
        std::cerr << "Parser error: expected ')' after while condition\n";
    }

    ASTNode* body = nullptr;
    if (check("{"))
    {
        body = parseBlock();
    }
    else
    {
        body = statement();
    }

    ASTNode* node = new ASTNode(NodeType::WHILE, "WHILE");
    node->left = condition;
    node->right = body;
    return node;
}

ASTNode* Parser::parseDoWhile()
{
    advance(); // Consume 'do'

    ASTNode* body = check("{") ? parseBlock() : statement();

    if (!match("while"))
    {
        std::cerr << "Parser error: expected 'while' after do-while body\n";
        return nullptr;
    }

    if (!match("("))
    {
        std::cerr << "Parser error: expected '(' after while in do-while\n";
        return nullptr;
    }

    ASTNode* condition = expression();

    if (!match(")"))
    {
        std::cerr << "Parser error: expected ')' after do-while condition\n";
    }

    if (!match(";"))
    {
        std::cerr << "Parser error: expected ';' after do-while\n";
    }

    ASTNode* node = new ASTNode(NodeType::DO_WHILE, "DO_WHILE");
    node->left = condition;
    node->right = body;
    return node;
}

ASTNode* Parser::parseBreak()
{
    advance(); // Consume 'break'
    if (!match(";"))
    {
        std::cerr << "Parser error: expected ';' after break\n";
    }
    return new ASTNode(NodeType::BREAK, "BREAK");
}

ASTNode* Parser::parseContinue()
{
    advance(); // Consume 'continue'
    if (!match(";"))
    {
        std::cerr << "Parser error: expected ';' after continue\n";
    }
    return new ASTNode(NodeType::CONTINUE, "CONTINUE");
}

ASTNode* Parser::parseGoto()
{
    advance(); // Consume 'goto'
    if (peek().type != TokenType::IDENTIFIER)
    {
        std::cerr << "Parser error: expected label identifier after goto\n";
        return nullptr;
    }
    std::string label = peek().value;
    advance();
    if (!match(";"))
    {
        std::cerr << "Parser error: expected ';' after goto label\n";
    }
    return new ASTNode(NodeType::GOTO, label);
}

ASTNode* Parser::parseSwitch()
{
    advance(); // Consume 'switch'

    if (!match("("))
    {
        std::cerr << "Parser error: expected '(' after switch\n";
        return nullptr;
    }

    ASTNode* expr = expression();

    if (!match(")"))
    {
        std::cerr << "Parser error: expected ')' after switch expression\n";
    }

    if (!match("{"))
    {
        std::cerr << "Parser error: expected '{' after switch\n";
        return nullptr;
    }

    ASTNode* switchNode = new ASTNode(NodeType::SWITCH, "SWITCH");
    switchNode->left = expr;

    while (!check("}") && !(peek().type == TokenType::UNKNOWN && peek().value.empty()))
    {
        if (check("case"))
        {
            advance(); // Consume 'case'
            ASTNode* caseExpr = expression();
            if (!match(":"))
            {
                std::cerr << "Parser error: expected ':' after case expression\n";
            }
            ASTNode* caseNode = new ASTNode(NodeType::CASE, "CASE");
            caseNode->left = caseExpr;
            while (!check("case") && !check("default") && !check("}") &&
                   !(peek().type == TokenType::UNKNOWN && peek().value.empty()))
            {
                ASTNode* stmt = statement();
                if (stmt)
                {
                    caseNode->children.push_back(stmt);
                }
            }
            switchNode->children.push_back(caseNode);
        }
        else if (check("default"))
        {
            advance(); // Consume 'default'
            if (!match(":"))
            {
                std::cerr << "Parser error: expected ':' after default\n";
            }
            ASTNode* defaultNode = new ASTNode(NodeType::DEFAULT, "DEFAULT");
            while (!check("case") && !check("default") && !check("}") &&
                   !(peek().type == TokenType::UNKNOWN && peek().value.empty()))
            {
                ASTNode* stmt = statement();
                if (stmt)
                {
                    defaultNode->children.push_back(stmt);
                }
            }
            switchNode->children.push_back(defaultNode);
        }
        else
        {
            std::cerr << "Parser error: expected 'case' or 'default' inside switch\n";
            advance();
        }
    }

    if (!match("}"))
    {
        std::cerr << "Parser error: expected '}' at end of switch\n";
    }

    return switchNode;
}

// ============================================================
// For statement
// ============================================================

ASTNode* Parser::parseFor()
{
    advance(); // Consume 'for'

    if (!match("("))
    {
        std::cerr << "Parser error: expected '(' after for\n";
        return nullptr;
    }

    // Init
    ASTNode* init = nullptr;
    if (!check(";"))
    {
        Token t = peek();
        if (isTypeStart(t))
        {
            init = varDeclaration(); // varDeclaration already consumes the ';'
        }
        else
        {
            init = assignmentOrExpr();
            match(";");
        }
    }
    else
    {
        match(";");
    }

    // Condition
    ASTNode* cond = nullptr;
    if (!check(";"))
    {
        cond = expression();
    }
    else
    {
        cond = new ASTNode(NodeType::NUMBER, "1");
    }
    match(";");

    // Update
    ASTNode* update = nullptr;
    if (!check(")"))
    {
        Token id = peek();
        Token next = peekNext();
        if (id.type == TokenType::IDENTIFIER &&
            (next.value == "=" || next.value == "+=" || next.value == "-=" ||
             next.value == "*=" || next.value == "/=" || next.value == "%="))
        {
            advance(); // id
            std::string opStr = advance().value;
            ASTNode* rhs = expression();
            if (opStr == "=")
            {
                ASTNode* assign = new ASTNode(NodeType::ASSIGN, "=");
                assign->left = new ASTNode(NodeType::IDENTIFIER, id.value);
                assign->right = rhs;
                update = assign;
            }
            else
            {
                ASTNode* binOp = new ASTNode(NodeType::BINARY_OP, std::string(1, opStr[0]));
                binOp->left = new ASTNode(NodeType::IDENTIFIER, id.value);
                binOp->right = rhs;
                ASTNode* assign = new ASTNode(NodeType::ASSIGN, "=");
                assign->left = new ASTNode(NodeType::IDENTIFIER, id.value);
                assign->right = binOp;
                update = assign;
            }
        }
        else
        {
            update = expression();
        }
    }
    if (!match(")"))
    {
        std::cerr << "Parser error: expected ')' in for loop\n";
    }

    // Body
    ASTNode* body = nullptr;
    if (check("{"))
    {
        body = parseBlock();
    }
    else
    {
        body = statement();
    }

    ASTNode* node = new ASTNode(NodeType::FOR, "FOR");
    node->left = init;
    node->right = cond;
    node->third = update;
    node->fourth = body;
    return node;
}

// ============================================================
// Statement
// ============================================================

ASTNode* Parser::statement()
{
    while (match(";"))
    {
    }

    // Storage-class state does not carry across statements.
    pendingExtern = false;

    Token t = peek();

    if (t.type == TokenType::UNKNOWN && t.value.empty())
    {
        return nullptr;
    }

    // --------------------------------------------------------
    // Storage-class specifiers:
    //
    //     extern int add(int a, int b);
    //     static int counter;
    //
    // They only affect linkage; the compiler treats a
    // file-scope declaration as a global either way.
    // --------------------------------------------------------
    while (t.type == TokenType::KEYWORD &&
           (t.value == "extern" || t.value == "static"))
    {
        if (t.value == "extern")
            pendingExtern = true;

        advance();
        t = peek();
    }

    if (t.type == TokenType::IDENTIFIER &&
        pos + 1 < tokens.size() &&
        tokens[pos + 1].value == ":")
    {
        std::string label = t.value;
        advance(); // identifier
        advance(); // ':'
        return new ASTNode(NodeType::LABEL_STMT, label);
    }

    if (t.type == TokenType::KEYWORD)
    {
        if (t.value == "if")
        {
            return parseIf();
        }
        if (t.value == "while")
        {
            return parseWhile();
        }
        if (t.value == "do")
        {
            return parseDoWhile();
        }
        if (t.value == "for")
        {
            return parseFor();
        }
        if (t.value == "break")
        {
            return parseBreak();
        }
        if (t.value == "continue")
        {
            return parseContinue();
        }
        if (t.value == "switch")
        {
            return parseSwitch();
        }
        if (t.value == "goto")
        {
            return parseGoto();
        }
        if (t.value == "return")
        {
            return parseReturn();
        }
        if (t.value == "typedef")
        {
            return parseTypedef();
        }
        if (t.value == "enum" &&
            ((pos + 1 < tokens.size() && tokens[pos + 1].value == "{") ||
             (pos + 2 < tokens.size() && tokens[pos + 2].value == "{")))
        {
            return parseEnum();
        }
        if ((t.value == "struct" || t.value == "union") &&
            ((pos + 1 < tokens.size() && tokens[pos + 1].value == "{") ||
             (pos + 2 < tokens.size() && tokens[pos + 2].value == "{")))
        {
            return parseStructOrUnion(t.value == "union");
        }
        if (t.value == "else")
        {
            std::cerr << "Parser error [line " << t.line << "]: unexpected 'else'\n";
            advance();
            return nullptr;
        }
        if (isTypeStart(t))
        {
            size_t savedPos = pos;
            parseTypeSpec();

            if (peek().type == TokenType::IDENTIFIER)
            {
                advance(); // identifier
                bool isFunction = check("(");
                pos = savedPos;

                if (isFunction)
                {
                    return parseFunction();
                }
            }

            pos = savedPos;
            return varDeclaration();
        }
    }

    if (isTypeStart(t))
    {
        return varDeclaration();
    }

    if (check("{"))
    {
        return parseBlock();
    }

    if (t.type == TokenType::IDENTIFIER || t.type == TokenType::NUMBER ||
        t.type == TokenType::STRING || check("(") || check("!") || check("-") ||
        check("+") || check("*") || check("&") || check("~"))
    {
        return assignmentOrExpr();
    }

    std::cerr << "Parser error [line " << t.line << "]: unexpected token '" << t.value << "'\n";
    advance();
    return nullptr;
}

// ============================================================
// Check whether token is a type keyword
// ============================================================

bool Parser::isTypeKeyword(const Token& token) const
{
    if (token.type != TokenType::KEYWORD)
        return false;

    return token.value == "int" ||
           token.value == "bool" ||
           token.value == "string" ||
           token.value == "void" ||
           token.value == "char" ||
           token.value == "float" ||
           token.value == "double" ||
           token.value == "unsigned" ||
           token.value == "signed" ||
           token.value == "long" ||
           token.value == "short" ||
           token.value == "const";
}

bool Parser::isTypeStart(const Token& token) const
{
    if (isTypeKeyword(token))
        return true;
    if (token.type == TokenType::KEYWORD &&
        (token.value == "struct" || token.value == "union" || token.value == "enum"))
        return true;
    if (token.type == TokenType::IDENTIFIER &&
        typedefNames.find(token.value) != typedefNames.end())
        return true;
    return false;
}

std::string Parser::parseTypeSpec()
{
    std::string prefix;
    while (peek().type == TokenType::KEYWORD &&
           (peek().value == "const" || peek().value == "unsigned" ||
            peek().value == "signed" || peek().value == "long" ||
            peek().value == "short"))
    {
        if (!prefix.empty()) prefix += " ";
        prefix += advance().value;
    }

    std::string base;
    if (peek().type == TokenType::KEYWORD &&
        (peek().value == "struct" || peek().value == "union" || peek().value == "enum"))
    {
        std::string kw = advance().value;
        if (peek().type == TokenType::IDENTIFIER)
        {
            base = kw + " " + advance().value;
        }
        else
        {
            base = kw;
        }
    }
    else if (peek().type == TokenType::IDENTIFIER &&
             typedefNames.find(peek().value) != typedefNames.end() &&
             !(!prefix.empty() &&
               pos + 1 < tokens.size() &&
               tokens[pos + 1].value == ";"))
    {
        // The "!" guard keeps a typedef name that is immediately
        // followed by ';' from being swallowed as the base type when a
        // prefix is already present.  This happens when a typedef is
        // redeclared, e.g. "typedef unsigned long size_t;" in a second
        // system header:
        //
        //     typedef unsigned long size_t;
        //                           ^ actually the alias
        base = typedefNames[advance().value];
    }
    else if (isTypeKeyword(peek()))
    {
        base = advance().value;
    }
    else if (!prefix.empty())
    {
        // e.g. "unsigned" or "long" alone -> default to int
        base = "int";
    }

    std::string fullType = prefix.empty() ? base : (prefix + " " + base);
    while (match("*"))
    {
        fullType += "*";
    }
    return fullType;
}

ASTNode* Parser::parseStructOrUnion(bool isUnion, bool allowDeclarators)
{
    advance(); // consume 'struct' or 'union'

    std::string name;
    if (peek().type == TokenType::IDENTIFIER)
    {
        name = advance().value;
    }

    if (name.empty())
    {
        name = "__anon_" +
               std::string(isUnion ? "union" : "struct") +
               "_" + std::to_string(++anonymousTypeCounter);
    }

    if (!match("{"))
    {
        std::cerr << "Parser error: expected '{' in struct/union definition\n";
        return nullptr;
    }

    ASTNode* node = new ASTNode(
        isUnion ? NodeType::UNION_DECL : NodeType::STRUCT_DECL,
        name);

    // Fields are never file-scope variables.
    bool previousTopLevel = topLevel;
    topLevel = false;

    while (!check("}") &&
           !(peek().type == TokenType::UNKNOWN && peek().value.empty()))
    {
        if (!isTypeStart(peek()))
        {
            std::cerr
                << "Parser error [line "
                << peek().line
                << "]: expected field type in "
                << (isUnion ? "union" : "struct")
                << " '"
                << name
                << "'\n";

            advance();
            continue;
        }

        ASTNode* field = varDeclaration();

        if (field)
        {
            node->children.push_back(field);
        }
        else
        {
            advance();
        }
    }

    if (!match("}"))
    {
        std::cerr
            << "Parser error: expected '}' at end of "
            << (isUnion ? "union" : "struct")
            << " definition\n";
    }

    topLevel = previousTopLevel;

    // --------------------------------------------------------
    // Optional declarators after the closing brace:
    //
    //     struct Point { int x; int y; } p;
    // --------------------------------------------------------
    if (allowDeclarators && peek().type == TokenType::IDENTIFIER)
    {
        ASTNode* declarations = new ASTNode(NodeType::BLOCK, "DECLARATIONS");

        while (peek().type == TokenType::IDENTIFIER)
        {
            std::string pointerSuffix;

            while (match("*"))
            {
                pointerSuffix += "*";
            }

            std::string declaratorName = advance().value;

            ASTNode* decl = new ASTNode(
                NodeType::VAR_DECL,
                std::string(isUnion ? "union " : "struct ") +
                    name + pointerSuffix);

            decl->left = new ASTNode(NodeType::IDENTIFIER, declaratorName);
            decl->isGlobal = topLevel;

            if (match("="))
            {
                if (check("{"))
                {
                    decl->third = parseInitializer();
                }
                else
                {
                    decl->right = assignmentExpression();
                }
            }

            declarations->children.push_back(decl);

            if (!match(","))
            {
                break;
            }
        }

        match(";");
        node->left = declarations;
    }
    else if (allowDeclarators)
    {
        match(";");
    }

    return node;
}

ASTNode* Parser::parseEnum(bool allowDeclarators)
{
    advance(); // consume 'enum'

    std::string name;
    if (peek().type == TokenType::IDENTIFIER)
    {
        name = advance().value;
    }

    if (name.empty())
    {
        name = "__anon_enum_" + std::to_string(++anonymousTypeCounter);
    }

    if (!match("{"))
    {
        std::cerr << "Parser error: expected '{' in enum definition\n";
        return nullptr;
    }

    ASTNode* node = new ASTNode(NodeType::ENUM_DECL, name);
    int nextVal = 0;

    while (!check("}") &&
           !(peek().type == TokenType::UNKNOWN && peek().value.empty()))
    {
        if (peek().type != TokenType::IDENTIFIER)
        {
            advance();
            continue;
        }

        std::string enumerator = advance().value;
        ASTNode* item = new ASTNode(NodeType::VAR_DECL, enumerator);

        if (match("="))
        {
            ASTNode* value = assignmentExpression();
            item->right = value;

            if (value && value->type == NodeType::NUMBER)
            {
                nextVal = std::stoi(value->value) + 1;
            }
        }
        else
        {
            item->right = new ASTNode(NodeType::NUMBER, std::to_string(nextVal++));
        }

        node->children.push_back(item);

        match(",");
    }

    if (!match("}"))
    {
        std::cerr << "Parser error: expected '}' at end of enum definition\n";
    }

    if (allowDeclarators && peek().type == TokenType::IDENTIFIER)
    {
        ASTNode* declarations = new ASTNode(NodeType::BLOCK, "DECLARATIONS");

        while (peek().type == TokenType::IDENTIFIER)
        {
            std::string pointerSuffix;

            while (match("*"))
            {
                pointerSuffix += "*";
            }

            std::string declaratorName = advance().value;

            ASTNode* decl = new ASTNode(
                NodeType::VAR_DECL,
                "enum " + name + pointerSuffix);

            decl->left = new ASTNode(NodeType::IDENTIFIER, declaratorName);
            decl->isGlobal = topLevel;

            if (match("="))
            {
                decl->right = assignmentExpression();
            }

            declarations->children.push_back(decl);

            if (!match(","))
            {
                break;
            }
        }

        match(";");
        node->left = declarations;
    }
    else if (allowDeclarators)
    {
        match(";");
    }

    return node;
}

ASTNode* Parser::parseTypedef()
{
    advance(); // consume 'typedef'

    ASTNode* definition = nullptr;
    std::string origType;

    if (peek().type == TokenType::KEYWORD &&
        (peek().value == "struct" ||
         peek().value == "union" ||
         peek().value == "enum"))
    {
        std::string kind = peek().value;
        bool isDefinition = false;

        // Look ahead for:  struct [tag] {
        size_t look = pos + 1;

        if (look < tokens.size() &&
            tokens[look].type == TokenType::IDENTIFIER)
        {
            ++look;
        }

        if (look < tokens.size() && tokens[look].value == "{")
        {
            isDefinition = true;
        }

        if (isDefinition)
        {
            if (kind == "enum")
            {
                definition = parseEnum(false);
            }
            else
            {
                definition = parseStructOrUnion(kind == "union", false);
            }

            if (!definition)
            {
                return nullptr;
            }

            origType = kind + " " + definition->value;
        }
        else
        {
            origType = parseTypeSpec();
        }
    }
    else
    {
        origType = parseTypeSpec();
    }

    // --------------------------------------------------------
    // Function pointer typedef:
    //
    //     typedef int (*BinOp)(int, int);
    // --------------------------------------------------------
    if (check("(") &&
        pos + 1 < tokens.size() &&
        tokens[pos + 1].value == "*")
    {
        advance(); // '('
        advance(); // '*'

        if (peek().type != TokenType::IDENTIFIER)
        {
            std::cerr << "Parser error: expected identifier in typedef\n";
            return nullptr;
        }

        std::string fpAlias = advance().value;

        match(")"); // ')'

        if (match("("))
        {
            int depth = 1;

            while (depth > 0 &&
                   !(peek().type == TokenType::UNKNOWN &&
                     peek().value.empty()))
            {
                if (check("("))
                    ++depth;
                else if (check(")"))
                    --depth;

                advance();
            }
        }

        match(";");

        typedefNames[fpAlias] = origType + "(*)";

        ASTNode* node = new ASTNode(NodeType::TYPEDEF_DECL, fpAlias);
        node->inferredType = typedefNames[fpAlias];

        return node;
    }

    if (peek().type != TokenType::IDENTIFIER)
    {
        std::cerr << "Parser error: expected identifier in typedef\n";
        return nullptr;
    }

    std::string alias = advance().value;

    match(";");

    typedefNames[alias] = origType;

    ASTNode* node = new ASTNode(NodeType::TYPEDEF_DECL, alias);
    node->inferredType = origType;
    node->left = definition;

    return node;
}


// ============================================================
// Function definition
//
// function:
//     type IDENTIFIER '(' parameters ')' block
//
// Example:
//
// int add(int a, int b) {
//     return a + b
// }
// ============================================================

ASTNode* Parser::parseFunction()
{
    std::string fullReturnType = parseTypeSpec();

    Token name = peek();

    if (name.type != TokenType::IDENTIFIER)
    {
        std::cerr
            << "Parser error [line "
            << name.line
            << "]: expected function name after return type\n";

        return nullptr;
    }

    advance();

    if (!match("("))
    {
        std::cerr
            << "Parser error [line "
            << name.line
            << "]: expected '(' after function name\n";

        return nullptr;
    }

    ASTNode* function =
        new ASTNode(NodeType::FUNCTION, name.value);

    // Store return type in fourth field.
    function->fourth =
        new ASTNode(NodeType::IDENTIFIER, fullReturnType);

    // ========================================================
    // Parameters
    // ========================================================

    if (!check(")"))
    {
        // Special case: f(void)
        if (peek().type == TokenType::KEYWORD &&
            peek().value == "void" &&
            pos + 1 < tokens.size() &&
            tokens[pos + 1].value == ")")
        {
            advance();
        }
        else
        {
            while (true)
            {
                // --------------------------------------------
                // Variadic marker:  ..., int last)
                // --------------------------------------------
                if (check(".") &&
                    pos + 2 < tokens.size() &&
                    tokens[pos + 1].value == "." &&
                    tokens[pos + 2].value == ".")
                {
                    advance();
                    advance();
                    advance();

                    function->isVariadic = true;
                    break;
                }

                Token paramType = peek();

                if (!isTypeStart(paramType))
                {
                    std::cerr
                        << "Parser error [line "
                        << paramType.line
                        << "]: expected parameter type\n";

                    freeAST(function);
                    return nullptr;
                }

                std::string fullParamType = parseTypeSpec();

                std::string parameterName;

                // --------------------------------------------
                // Function pointer parameter:
                //
                //     int apply(int (*fn)(int, int), int a)
                //
                // The name is optional in a prototype.
                // --------------------------------------------
                if (check("(") &&
                    pos + 1 < tokens.size() &&
                    tokens[pos + 1].value == "*")
                {
                    advance(); // '('
                    advance(); // '*'

                    if (peek().type == TokenType::IDENTIFIER)
                    {
                        parameterName = advance().value;
                    }
                    else if (!check(")"))
                    {
                        std::cerr
                            << "Parser error [line "
                            << paramType.line
                            << "]: expected parameter name\n";

                        freeAST(function);
                        return nullptr;
                    }

                    fullParamType += "(*)";

                    match(")");

                    if (match("("))
                    {
                        int depth = 1;

                        while (depth > 0 &&
                               !(peek().type == TokenType::UNKNOWN &&
                                 peek().value.empty()))
                        {
                            if (check("("))
                                ++depth;
                            else if (check(")"))
                                --depth;

                            advance();
                        }
                    }
                }
                else if (peek().type == TokenType::IDENTIFIER)
                {
                    parameterName = advance().value;
                }

                // Array parameters keep their pointer-like type.
                while (check("["))
                {
                    advance();

                    while (!check("]") &&
                           !(peek().type == TokenType::UNKNOWN &&
                             peek().value.empty()))
                    {
                        advance();
                    }

                    match("]");
                }

                ASTNode* parameter =
                    new ASTNode(NodeType::IDENTIFIER, parameterName);

                // Parameter type is stored in the parameter's
                // fourth field.
                parameter->fourth =
                    new ASTNode(NodeType::IDENTIFIER, fullParamType);

                function->children.push_back(parameter);

                if (match(","))
                {
                    continue;
                }

                break;
            }
        }
    }

    if (!match(")"))
    {
        std::cerr
            << "Parser error [line "
            << name.line
            << "]: expected ')' after parameters\n";

        freeAST(function);
        return nullptr;
    }

    // ========================================================
    // Function prototype / forward declaration
    // ========================================================

    if (match(";"))
    {
        function->left = nullptr;
        return function;
    }

    // ========================================================
    // Function body
    // ========================================================

    if (!check("{"))
    {
        std::cerr
            << "Parser error [line "
            << name.line
            << "]: expected '{' before function body\n";

        freeAST(function);
        return nullptr;
    }

    function->left = parseBlock();

    if (!function->left)
    {
        freeAST(function);
        return nullptr;
    }

    return function;
}

// ============================================================
// Parse Program
// ============================================================

std::vector<ASTNode*> Parser::parseProgram()
{
    std::vector<ASTNode*> statements;

    while (pos < tokens.size())
    {
        topLevel = true;
        ASTNode* node = statement();

        if (node)
        {
            statements.push_back(node);
        }
        else
        {
            if (pos < tokens.size())
            {
                advance();
            }
        }
    }

    return statements;
}