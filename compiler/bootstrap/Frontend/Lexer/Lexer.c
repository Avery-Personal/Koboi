#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "Tokens.h"
#include "Lexer.h"

int IsDigit(int Character) {
    if (Character >= '0' && Character <= '9')
        return 1;
    else
        return 0;
}

int IsAlphanumericNumber(int Character) {
    if ((Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z') || (Character >= '0' && Character <= '9'))
        return 1;
    else
        return 0;
}

int IsAlphanumeric(int Character) {
    if ((Character >= 'a' && Character <= 'z') || (Character >= 'A' && Character <= 'Z'))
        return 1;
    else
        return 0;
}

int TokenIsOperator(TokenType Type) {
    switch (Type) {
        case TOKEN_PLUS:
        case TOKEN_MINUS:
        case TOKEN_STAR:
        case TOKEN_SLASH:
        case TOKEN_PERCENT: return 1;

        default: return 0;
    }
}

const char *TokenTypeToString(TokenType Type) {
    switch (Type) {
        case TOKEN_IDENTIFIER: return "IDENTIFIER";
        case TOKEN_IDENTIFIER_SPECIAL: return "IDENTIFIER_SPECIAL";

        case TOKEN_INT_LITERAL: return "INT_LITERAL";
        case TOKEN_FLOAT_LITERAL: return "FLOAT_LITERAL";
        case TOKEN_STRING_LITERAL: return "STRING_LITERAL";
        case TOKEN_CHAR_LITERAL: return "CHAR_LITERAL";
        case TOKEN_BOOL_LITERAL: return "BOOL_LITERAL";

        case TOKEN_NONE: return "NONE";

        case TOKEN_STATIC: return "STATIC";
        case TOKEN_CONST: return "CONST";

        case TOKEN_FUNCTION: return "FUNCTION";
        case TOKEN_RETURN: return "RETURN";

        case TOKEN_IF: return "IF";
        case TOKEN_ELSE: return "ELSE";
        case TOKEN_FOR: return "FOR";
        case TOKEN_WHILE: return "WHILE";
        case TOKEN_BREAK: return "BREAK";
        case TOKEN_MATCH: return "MATCH";

        case TOKEN_INT: return "INT";
        case TOKEN_FLOAT: return "FLOAT";
        case TOKEN_BOOL: return "BOOL";
        case TOKEN_STRING: return "STRING";
        case TOKEN_VOID: return "VOID";

        case TOKEN_ENUM: return "ENUM";
        case TOKEN_STRUCT: return "STRUCT";

        case TOKEN_EQUAL: return "EQUAL";
        case TOKEN_PLUS_EQUAL: return "PLUS_EQUAL";
        case TOKEN_MINUS_EQUAL: return "MINUS_EQUAL";

        case TOKEN_PLUS: return "PLUS";
        case TOKEN_MINUS: return "MINUS";
        case TOKEN_STAR: return "STAR";
        case TOKEN_SLASH: return "SLASH";
        case TOKEN_PERCENT: return "PERCENT";

        case TOKEN_MATCH_ARROW: return "MATCH_ARROW";
        case TOKEN_EQUAL_EQUAL: return "EQUAL_EQUAL";
        case TOKEN_NE: return "NOT_EQUAL";
        case TOKEN_GT: return "GREATER_THAN";
        case TOKEN_GE: return "GREATER_EQUAL";
        case TOKEN_LT: return "LESS_THAN";
        case TOKEN_LE: return "LESS_EQUAL";

        case TOKEN_AND: return "AND";
        case TOKEN_OR: return "OR";
        case TOKEN_EXCLAMATION: return "EXCLAMATION";

        case TOKEN_DOT: return "DOT";

        case TOKEN_AMPERSAND: return "AMPERSAND";

        case TOKEN_ARROW: return "ARROW";
        case TOKEN_COLON: return "COLON";
        case TOKEN_DOUBLE_COLON: return "DOUBLE_COLON";
        case TOKEN_COMMA: return "COMMA";
        case TOKEN_SEMICOLON: return "SEMICOLON";

        case TOKEN_LPAREN: return "LPAREN";
        case TOKEN_RPAREN: return "RPAREN";
        case TOKEN_LBRACE: return "LBRACE";
        case TOKEN_RBRACE: return "RBRACE";
        case TOKEN_LBRACKET: return "LBRACKET";
        case TOKEN_RBRACKET: return "RBRACKET";

        case TOKEN_NEWLINE: return "NEWLINE";

        case TOKEN_EOF: return "EOF";
        case TOKEN_ERROR: return "ERROR";

        default: return "UNKNOWN";
    }
}

int LexerIsAtEnd(Lexer *_Lexer) {
    return _Lexer -> Cursor >= _Lexer -> Length;
}

void LexerSkipWC(Lexer *_Lexer) {
    while (!LexerIsAtEnd(_Lexer)) {
        char Character = LexerPeek(_Lexer);

        if (Character == ' ' || Character == '\t' || Character == '\r') {
            LexerNext(_Lexer);
        } else if (Character == '\n') {
            LexerNext(_Lexer);
        } else if (Character == '^') {
            while (!LexerIsAtEnd(_Lexer) && LexerPeek(_Lexer) != '\n')
                LexerNext(_Lexer);
        } else if (Character == '!' && _Lexer -> Cursor + 1 < _Lexer -> Length && _Lexer -> Source[_Lexer -> Cursor + 1] == '^') {
            while (!LexerIsAtEnd(_Lexer) && LexerPeek(_Lexer) != '\n')
                LexerNext(_Lexer);
        } else if (Character == '/' && _Lexer -> Cursor + 1 < _Lexer -> Length && _Lexer -> Source[_Lexer -> Cursor + 1] == '/') {
            LexerNext(_Lexer);
            LexerNext(_Lexer);

            while (!LexerIsAtEnd(_Lexer) && LexerPeek(_Lexer) != '\n')
                LexerNext(_Lexer);
        } else if (Character == '/' && _Lexer -> Cursor + 1 < _Lexer -> Length && _Lexer -> Source[_Lexer -> Cursor + 1] == '*') {
            LexerNext(_Lexer);
            LexerNext(_Lexer);

            while (!LexerIsAtEnd(_Lexer)) {
                if (LexerPeek(_Lexer) == '*' && _Lexer -> Cursor + 1 < _Lexer -> Length && _Lexer -> Source[_Lexer -> Cursor + 1] == '/') {
                    LexerNext(_Lexer);
                    LexerNext(_Lexer);

                    break;
                }

                LexerNext(_Lexer);
            }
        }

        else break;
    }
}

static void ApplyTokenContext(Lexer *_Lexer, Token *_Token) {
    if (_Lexer -> Context.MatchDepth > 0)
        _Token -> Flags |= TOKEN_FLAG_BINARY << 10;
}

TokenType ResolveIdentifier(const char *Start, size_t Len) {
    switch (Start[0]) {
        case 'f':
            if (Len == 2 && memcmp(Start, "fn", 2) == 0) return TOKEN_FUNCTION;
            if (Len == 3 && memcmp(Start, "for", 3) == 0) return TOKEN_FOR;

            break;

        case 'r':
            if (Len == 6 && memcmp(Start, "return", 6) == 0) return TOKEN_RETURN;

            break;

        case 'e':
            if (Len == 4 && memcmp(Start, "else", 4) == 0) return TOKEN_ELSE;
            if (Len == 4 && memcmp(Start, "enum", 4) == 0) return TOKEN_ENUM;

            break;

        case 'i':
            if (Len == 2 && memcmp(Start, "if", 2) == 0) return TOKEN_IF;
            if (Len == 3 && memcmp(Start, "int", 3) == 0) return TOKEN_INT;

            break;

        case 's':
            if (Len == 6 && memcmp(Start, "static", 6) == 0) return TOKEN_STATIC;
            if (Len == 6 && memcmp(Start, "struct", 6) == 0) return TOKEN_STRUCT;

            break;

        case 'c':
            if (Len == 5 && memcmp(Start, "const", 5) == 0) return TOKEN_CONST;

            break;

        case 'm':
            if (Len == 5 && memcmp(Start, "match", 5) == 0) return TOKEN_MATCH;

            break;

        case 'b':
            if (Len == 4 && memcmp(Start, "bool", 4) == 0) return TOKEN_BOOL;
            if (Len == 5 && memcmp(Start, "break", 5) == 0) return TOKEN_BREAK;

            break;

        case 'v':
            if (Len == 4 && memcmp(Start, "void", 4) == 0) return TOKEN_VOID;

            break;

        case 'w':
            if (Len == 5 && memcmp(Start, "while", 5) == 0) return TOKEN_WHILE;

            break;
    }

    if (Len == 4 && memcmp(Start, "true", 4) == 0) return TOKEN_BOOL_LITERAL;
    if (Len == 5 && memcmp(Start, "false", 5) == 0) return TOKEN_BOOL_LITERAL;

    if (Len == 4 && memcmp(Start, "None", 4) == 0) return TOKEN_NONE;
    
    return TOKEN_IDENTIFIER;
}

Lexer LexerCreate(const char *Source) {
    Lexer _Lexer = {0};

    _Lexer.Source = Source;
    _Lexer.Length = strlen(Source);
    _Lexer.Cursor = 0;
    _Lexer.Line = 1;
    _Lexer.Column = 1;

    return _Lexer;
}

char LexerPeek(Lexer *_Lexer) {
    if (_Lexer -> Cursor >= _Lexer -> Length)
        return '\0';

    return _Lexer -> Source[_Lexer -> Cursor];
}

Token LexerPeekToken(Lexer *_Lexer) {
    if (!_Lexer -> HasPeeked) {
        _Lexer -> PeekedToken = LexerNextToken(_Lexer);
        _Lexer -> HasPeeked = 1;
    }

    return _Lexer -> PeekedToken;
}

Token LexerConsumePeek(Lexer *_Lexer) {
    if (_Lexer -> HasPeeked) {
        _Lexer -> HasPeeked = 0;
        return _Lexer -> PeekedToken;
    }

    return LexerNextToken(_Lexer);
}

char LexerNext(Lexer *_Lexer) {
    char Character = LexerPeek(_Lexer);

    switch (Character) {
        case '{':
            _Lexer -> BraceDepth++;

            if (_Lexer -> InMatch) {
                _Lexer -> Context.MatchDepth++;
                _Lexer -> InMatch = 0;
            }

            break;

        case '}':
            _Lexer -> BraceDepth--;

            if (_Lexer -> Context.MatchDepth > 0)
                _Lexer -> Context.MatchDepth--;

            break;

        case '(':
            _Lexer -> ParenDepth++;

            break;

        case ')':
            _Lexer -> ParenDepth--;

            break;

        case '[':
            _Lexer -> BracketDepth++;

            break;

        case ']':
            _Lexer -> BracketDepth--;

            break;
    }

    if (Character == '\n') {
        _Lexer -> Line++;
        _Lexer -> Column = 1;
    } else {
        _Lexer -> Column++;
    }

    if (_Lexer -> Cursor < _Lexer -> Length)
        _Lexer -> Cursor++;

    return Character;
}

static DiagnosticSpan LexerSpan(Lexer *_Lexer, uint32_t Line, uint32_t Column, size_t StartOffset) {
    size_t Length = _Lexer -> Cursor > StartOffset ? _Lexer -> Cursor - StartOffset : 1;

    return DiagnosticSpanMake(Line, Column, (uint32_t) Length);
}

static void LexerDiagnose(Lexer *_Lexer, DiagnosticLevel Level, const char *Code, DiagnosticSpan Span, const char *Message, const char *Hint) {
    if (!_Lexer -> Diagnostics) {
        fprintf(stderr, "[Lexer] %u:%u: %s\n", Span.Line, Span.Column, Message);

        return;
    }

    Diagnostic *Entry = DiagnosticReport(_Lexer -> Diagnostics, Level, DIAG_STAGE_LEXER, Code, Span, "%s", Message);

    if (Hint)
        DiagnosticHint(Entry, "%s", Hint);
}

static void LexerFail(Lexer *_Lexer, const char *Code, DiagnosticSpan Span, const char *Message, const char *Hint) {
    if (_Lexer -> HasError)
        return;

    LexerDiagnose(_Lexer, DIAG_ERROR, Code, Span, Message, Hint);

    _Lexer -> HasError = 1;
}

Token LexerNextToken(Lexer *_Lexer) {
    LexerSkipWC(_Lexer);

    Token _Token = {0};
    static Token LastToken = {0};

    _Token.Line = _Lexer -> Line;
    _Token.Column = _Lexer -> Column;

    size_t StartOffset = _Lexer -> Cursor;

    char Character = LexerNext(_Lexer);

    if (_Lexer -> HasError) {
        Token NewToken = {0};
        NewToken.Type = TOKEN_EOF;

        return NewToken;
    }

    if (Character == '\0') {
        _Token.Type = TOKEN_EOF;
    } else if (IsAlphanumeric(Character) || Character == '_') {
        size_t Start = _Lexer -> Cursor - 1;

        while (IsAlphanumericNumber(LexerPeek(_Lexer)) || LexerPeek(_Lexer) == '_')
            LexerNext(_Lexer);

        _Token.Start = _Lexer -> Source + Start;
        _Token.Length = _Lexer -> Cursor - Start;

        _Token.Type = ResolveIdentifier(_Token.Start, _Token.Length);
    } else if (IsDigit(Character) || (Character == '.' && IsDigit(LexerPeek(_Lexer)))) {
        size_t Start = _Lexer -> Cursor - 1;

        int IsFloat = 0;
        int InvalidExponent = 0;

        if (Character == '0') {
            char Next = LexerPeek(_Lexer);

            if (Next == 'x') {
                LexerNext(_Lexer);

                size_t HexStart = _Lexer -> Cursor;

                while (IsDigit(LexerPeek(_Lexer)))
                    LexerNext(_Lexer);

                _Token.Type = TOKEN_INT_LITERAL;
                _Token.Literal.Int = strtoul(_Lexer -> Source + HexStart, NULL, 16);

                return _Token;
            }
        }

        while (IsDigit(LexerPeek(_Lexer)))
            LexerNext(_Lexer);

        if (LexerPeek(_Lexer) == '.') {
            IsFloat = 1;

            LexerNext(_Lexer);

            while (IsDigit(LexerPeek(_Lexer)))
                LexerNext(_Lexer);
        }

        if (LexerPeek(_Lexer) == 'e' || LexerPeek(_Lexer) == 'E') {
            IsFloat = 1;

            LexerNext(_Lexer);

            if (LexerPeek(_Lexer) == '+' || LexerPeek(_Lexer) == '-')
                LexerNext(_Lexer);

            if (!IsDigit(LexerPeek(_Lexer))) {
                InvalidExponent = 1;
            } else {
                while (IsDigit(LexerPeek(_Lexer)))
                    LexerNext(_Lexer);
            }
        }

        _Token.Start = _Lexer -> Source + Start;
        _Token.Length = _Lexer -> Cursor - Start;

        if (InvalidExponent) {
            _Token.Type = TOKEN_ERROR;

            LexerDiagnose(_Lexer, DIAG_ERROR, DIAGNOSTIC_LEXER_INVALID_NUMBER,LexerSpan(_Lexer, _Token.Line, _Token.Column, Start), "invalid exponent in numeric literal", "exponents must contain at least one digit after the optional sign");
        } else if (IsFloat) {
            _Token.Type = TOKEN_FLOAT_LITERAL;
            _Token.Literal.Float = strtod(_Token.Start, NULL);
        } else {
            _Token.Type = TOKEN_INT_LITERAL;
            _Token.Literal.Int = (uint64_t) strtoull(_Token.Start, NULL, 10);
        }
    } else if (Character == '"') {
        size_t Start = _Lexer -> Cursor;

        int Terminated = 0;
        int HitNewline = 0;

        while (!LexerIsAtEnd(_Lexer)) {
            uint32_t CharacterLine = _Lexer -> Line;
            uint32_t CharacterColumn = _Lexer -> Column;

            char NextCharacter = LexerNext(_Lexer);

            if (NextCharacter == '"') {
                Terminated = 1;

                break;
            }

            if (NextCharacter == '\n') {
                HitNewline = 1;

                LexerFail(_Lexer, DIAGNOSTIC_LEXER_NEWLINE_IN_STRING, LexerSpan(_Lexer, _Token.Line, _Token.Column, StartOffset), "newline in string literal", "close the string with '\"' before the end of the line");

                break;
            }

            if (NextCharacter == '\\') {
                char Escape = LexerNext(_Lexer);

                switch (Escape) {
                    case 'n': break;
                    case 't': break;
                    case '\\': break;
                    case '"': break;

                    default: LexerDiagnose(_Lexer, DIAG_ERROR, DIAGNOSTIC_LEXER_INVALID_ESCAPE, DiagnosticSpanMake(CharacterLine, CharacterColumn, 2), "invalid escape sequence", "valid escapes are: \\n, \\t, \\\\, \\\"");
                }
            }
        }

        if (!Terminated && !HitNewline)
            LexerFail(_Lexer, DIAGNOSTIC_LEXER_UNTERMINATED_STRING, LexerSpan(_Lexer, _Token.Line, _Token.Column, StartOffset), "unterminated string literal", "add a closing '\"' before the end of the file");

        _Token.Start = _Lexer -> Source + Start;
        _Token.Length = (Terminated || HitNewline) ? _Lexer -> Cursor - Start - 1 : _Lexer -> Cursor - Start;

        _Token.Type = TOKEN_STRING_LITERAL;

        char *Copy = malloc(_Token.Length + 1);

        memcpy(Copy, _Token.Start, _Token.Length);

        Copy[_Token.Length] = '\0';

        _Token.Literal.String = Copy;
    } else if (Character == '\'') {
        char Value = LexerNext(_Lexer);

        if (LexerNext(_Lexer) != '\'')
            LexerFail(_Lexer, DIAGNOSTIC_LEXER_INVALID_CHAR_LITERAL, LexerSpan(_Lexer, _Token.Line, _Token.Column, StartOffset), "invalid character literal", "character literals hold exactly one character, like 'a'");

        _Token.Type = TOKEN_CHAR_LITERAL;
        _Token.Literal.Int = (uint64_t) Value;
    } else {
        switch (Character) {
            case '+':
                if (LexerPeek(_Lexer) == '=') {
                    LexerNext(_Lexer);

                    _Token.Type = TOKEN_PLUS_EQUAL;
                } else {
                    _Token.Type = TOKEN_PLUS;
                }

                break;

            case '-':
                if (LexerPeek(_Lexer) == '=') {
                    LexerNext(_Lexer);

                    _Token.Type = TOKEN_MINUS_EQUAL;
                } else if (LexerPeek(_Lexer) == '>') {
                    LexerNext(_Lexer);

                    _Token.Type = TOKEN_ARROW;
                } else {
                    _Token.Type = TOKEN_MINUS;
                }

                break;

            case '*': _Token.Type = TOKEN_STAR; break;
            case '/': _Token.Type = TOKEN_SLASH; break;
            case '=':
                if (LexerPeek(_Lexer) == '=') {
                    LexerNext(_Lexer);

                    _Token.Type = TOKEN_EQUAL_EQUAL;
                } else {
                    _Token.Type = TOKEN_EQUAL;
                }

                break;

            case '!':
                if (LexerPeek(_Lexer) == '=') {
                    LexerNext(_Lexer);

                    _Token.Type = TOKEN_NE;
                } else {
                    _Token.Type = TOKEN_EXCLAMATION;
                }

                break;

            case '>':
                if (LexerPeek(_Lexer) == '=') {
                    LexerNext(_Lexer);

                    _Token.Type = TOKEN_GE;
                } else if (LexerPeek(_Lexer) == '>') {
                    LexerNext(_Lexer);

                    _Token.Type = TOKEN_MATCH_ARROW;
                } else {
                    _Token.Type = TOKEN_GT;
                }

                break;

            case '<':
                if (LexerPeek(_Lexer) == '=') {
                    LexerNext(_Lexer);

                    _Token.Type = TOKEN_LE;
                } else {
                    _Token.Type = TOKEN_LT;
                }

                break;

            case '.':
                if (LexerPeek(_Lexer) == '.') {
                    LexerNext(_Lexer);

                    _Token.Type = TOKEN_DOT;
                }

                break;
            
            case ':':
                if (LexerPeek(_Lexer) == ':') {
                    LexerNext(_Lexer);

                    _Token.Type = TOKEN_DOUBLE_COLON;
                } else {
                    _Token.Type = TOKEN_COLON;
                }

                break;

            case '&': _Token.Type = TOKEN_AMPERSAND; break;
            case '(': _Token.Type = TOKEN_LPAREN; break;
            case ')': _Token.Type = TOKEN_RPAREN; break;
            case '{': _Token.Type = TOKEN_LBRACE; break;
            case '}': _Token.Type = TOKEN_RBRACE; break;
            case '[': _Token.Type = TOKEN_LBRACKET; break;
            case ']': _Token.Type = TOKEN_RBRACKET; break;
            case '^': _Token.Type = TOKEN_ARROW; break;
            case ',': _Token.Type = TOKEN_COMMA; break;
            case ';': _Token.Type = TOKEN_SEMICOLON; break;

            default: {
                _Token.Type = TOKEN_ERROR;

                DiagnosticSpan Span = DiagnosticSpanMake(_Token.Line, _Token.Column, 1);

                if (Character == '@') {
                    LexerDiagnose(_Lexer, DIAG_ERROR, DIAGNOSTIC_LEXER_INVALID_CHARACTER, Span, "unexpected '@' outside attribute or macro", "did you mean to use a macro or annotation?");
                } else if (Character == '$') {
                    LexerDiagnose(_Lexer, DIAG_ERROR, DIAGNOSTIC_LEXER_INVALID_CHARACTER, Span, "unexpected '$' token", "this symbol is reserved for future features");
                } else {
                    char Message[64];

                    if (isprint((unsigned char) Character))
                        snprintf(Message, sizeof(Message), "unexpected character '%c'", Character);
                    else
                        snprintf(Message, sizeof(Message), "unexpected character (byte 0x%02X)", Character);

                    LexerDiagnose(_Lexer, DIAG_ERROR, DIAGNOSTIC_LEXER_INVALID_CHARACTER, Span, Message, "check for typos or invalid syntax");
                }

                break;
            }
        }
    }

    if (_Token.Type == TOKEN_INT_LITERAL || _Token.Type == TOKEN_FLOAT_LITERAL || _Token.Type == TOKEN_STRING_LITERAL || _Token.Type == TOKEN_CHAR_LITERAL) {
        _Token.Flags |= TOKEN_FLAG_LITERAL;
    } else if (TokenIsOperator(_Token.Type)) {
        _Token.Flags |= TOKEN_FLAG_OPERATOR;
        _Token.Flags |= TOKEN_FLAG_BINARY;
    } else if (_Token.Type == TOKEN_EXCLAMATION || _Token.Type == TOKEN_MINUS) {
        _Token.Flags |= TOKEN_FLAG_UNARY;
    }

    switch (_Token.Type) {
        case TOKEN_EQUAL:
        case TOKEN_PLUS_EQUAL:
        case TOKEN_MINUS_EQUAL:
            _Token.Flags |= TOKEN_FLAG_ASSIGNMENT;

            break;

        default: break;
    }

    Token Current = _Token;

    if (LastToken.Type == TOKEN_EQUAL && _Token.Type == TOKEN_EQUAL)
        LexerDiagnose(_Lexer, DIAG_ERROR, DIAGNOSTIC_LEXER_REPEATED_EQUALS, LexerSpan(_Lexer, _Token.Line, _Token.Column, StartOffset), "unexpected '=' after '='", "did you mean '=='?");

    if (LastToken.Type == TOKEN_FUNCTION && _Token.Type == TOKEN_FUNCTION)
        LexerDiagnose(_Lexer, DIAG_ERROR, DIAGNOSTIC_LEXER_DUPLICATE_KEYWORD, LexerSpan(_Lexer, _Token.Line, _Token.Column, StartOffset), "duplicate 'fn' keyword", "remove the redundant keyword");

    if ((_Token.Type == TOKEN_INT_LITERAL || _Token.Type == TOKEN_FLOAT_LITERAL) && (IsAlphanumeric(LexerPeek(_Lexer)) || LexerPeek(_Lexer) == '_'))
        LexerDiagnose(_Lexer, DIAG_ERROR, DIAGNOSTIC_LEXER_INVALID_NUMBER, LexerSpan(_Lexer, _Token.Line, _Token.Column, StartOffset), "invalid numeric literal", "identifiers cannot start with a number");

    Current.TokenIndex = _Lexer -> Cursor;

    ApplyTokenContext(_Lexer, &Current);

    LastToken = Current;
    
    return Current;
}

TokenStream Tokenize(Lexer *_Lexer) {
    TokenStream _TokenStream = {0};

    _TokenStream.Capacity = 64;
    _TokenStream.Data = malloc(sizeof(Token) * _TokenStream.Capacity);
    _TokenStream.Diagnostics = _Lexer -> Diagnostics;

    while (1) {
        Token _Token = LexerNextToken(_Lexer);

        _Token.Offset = _Lexer -> Cursor - 1;

        if (_TokenStream.Count >= _TokenStream.Capacity) {
            _TokenStream.Capacity *= 2;
            _TokenStream.Data = realloc(_TokenStream.Data, sizeof(Token) * _TokenStream.Capacity);
        }

        #ifdef LEXER_DEBUG
            printf("[Lexer] Line %i:%i | %s | Symbol: %.*s\n", _Lexer -> Line, _Lexer -> Column, TokenTypeToString(_Token.Type), _Token.Length, _Token.Start ? _Token.Start : "");
        #endif

        _TokenStream.Data[_TokenStream.Count++] = _Token;

        if (_Token.Type == TOKEN_EOF) {
            if (_Lexer -> BraceDepth > 0 && !_Lexer -> HasError)
                LexerDiagnose(_Lexer, DIAG_ERROR, DIAGNOSTIC_LEXER_UNCLOSED_BRACE, DiagnosticSpanMake(_Token.Line, _Token.Column, 1), "unclosed '{'", "expected '}' before the end of the file");

            break;
        }
    }

    return _TokenStream;
}