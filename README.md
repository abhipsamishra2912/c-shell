main.c inside src: should initialize shell, loop forever
in loop:
    print prompt a1 (keep in prompt.c)
    take user input -> after enter prompt again
    input parsing #TO-DO

for a3: 
lexer: 
    read input left to right, separate into tokens based on whitespace
    name each token like type 
    maximal munch
    also take care of 
        "" '' \ double backslash unquoted\c and quoted \c 
        quoted special symbols
        cshell: invalid syntax -> lexical error

parser:
    tokens that are valid:
    LINE  ->  ε // empty line
        |   WORD ARG // or word followed by arg
    ARG   ->  ε // arg can be empty
        |   WORD    ARG // or can have word followed by arg
        |   OP_LT   TGT // all of these otgether can be an arg
        |   OP_GT   TGT
        |   OP_GTGT TGT
        |   OP_PIPE CMD
        |   OP_SEMI CMD
        |   OP_AMP  BG
    CMD   ->  WORD ARG // command is also word with arg
    TGT   ->  WORD ARG
    BG    ->  ε
        |   WORD ARG