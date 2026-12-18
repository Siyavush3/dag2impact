# Security policy

dag2impact reads SQL, DDL, DAG code and owner files, and writes text files. It
does not execute the code it reads, it does not connect to databases, and it
makes no network connections. In the git mode it runs the local `git` program
with read-only commands (`rev-parse`, `ls-tree`, `cat-file`, `for-each-ref`, `log`).

## Report a vulnerability

Do not open a public issue for a security problem. Use
[GitHub private vulnerability reporting](https://github.com/Siyavush3/dag2impact/security/advisories/new).
Include the input files that cause the problem, if you can.

Examples of problems we want to know about:

- An input file that makes the tool crash, hang or use very much memory.
- An input file or a revision name that makes the tool write outside the
  output folder or run a command other than the git commands above.
- Text from the input that ends up in the HTML or Markdown report in a way that
  runs a script in a browser.

Only the latest release gets security fixes.
