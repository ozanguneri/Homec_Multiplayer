# PostgreSQL Client Runtime

Homec.Db loads PostgreSQL through `libpq.dll` at runtime.

Place the PostgreSQL Windows client DLLs in:

```text
Homec.Db/ThirdParty/PostgreSQL/bin
```

The folder must contain `libpq.dll` and the DLLs it depends on, commonly including OpenSSL and compression runtime DLLs from the same PostgreSQL `bin` directory.

You can also set `PostgreSqlClient.LibpqPath` in `config.json` to an absolute PostgreSQL `bin` directory, for example:

```json
"PostgreSqlClient": {
  "LibpqPath": "C:\\Program Files\\PostgreSQL\\16\\bin"
}
```
