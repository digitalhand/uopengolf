## Task Complexity and Execution Budget

For simple tasks:
- Single-file changes
- Git diff reviews
- Compiler errors
- API identifier validation
- Small bug fixes

Use the primary agent directly.

Do not delegate to subagents.
Do not create a comprehensive implementation plan.
Do not perform repository-wide exploration.
Inspect changed lines first.
Read additional files only when necessary.
Return the answer as soon as sufficient evidence exists.

For complex tasks:
- Multi-file architecture changes
- New gameplay systems
- Physics implementations
- Large refactoring

Use Plan mode and specialized subagents when beneficial.