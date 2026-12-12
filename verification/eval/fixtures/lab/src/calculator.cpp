#include "calculator.h"

#include "tokenizer.h"

namespace {

class Parser
{
public:
    explicit Parser(const std::vector<Token> &tokens) : m_tokens(tokens) {}

    int parseExpression() { return parseAddSub(); }

private:
    bool atEnd() const { return m_pos >= m_tokens.size(); }

    int parseAddSub()
    {
        int value = parseMulDiv();
        while (!atEnd() && !m_tokens[m_pos].isNumber) {
            const char op = m_tokens[m_pos].op;
            if (op != '+' && op != '-')
                break;
            ++m_pos;
            const int rhs = parseMulDiv();
            value = op == '+' ? value + rhs : value - rhs;
        }
        return value;
    }

    int parseMulDiv()
    {
        int value = parsePrimary();
        while (!atEnd() && !m_tokens[m_pos].isNumber) {
            const char op = m_tokens[m_pos].op;
            if (op != '*' && op != '/')
                break;
            ++m_pos;
            const int rhs = parsePrimary();
            value = op == '*' ? value * rhs : value / rhs;
        }
        return value;
    }

    int parsePrimary()
    {
        if (atEnd())
            return 0;
        const Token &token = m_tokens[m_pos];
        if (token.isNumber) {
            ++m_pos;
            return token.value;
        }
        if (token.op == '(') {
            ++m_pos;
            int value = parseAddSub();
            if (!atEnd() && m_tokens[m_pos].op == ')')
                ++m_pos;
            return value;
        }
        ++m_pos;
        return 0;
    }

    const std::vector<Token> m_tokens;
    size_t m_pos = 0;
};

} // namespace

int evaluate(const std::string &expression)
{
    Parser parser(tokenize(expression));
    return parser.parseExpression();
}
