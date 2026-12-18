# TypeScript

pnpm, vitest, eslint, prettier. Strict TypeScript. A subsystem is a pnpm package with no nested `src/`.

```
package.json   pnpm-workspace.yaml   pnpm-lock.yaml   VERSION
src/<package>/
├── package.json       # "private": true, "type": "module", no "version"
├── tsconfig.json      # from assets/typescript/tsconfig.json
├── main.ts            # a UI uses main.tsx + index.html + vite.config.ts
├── config/
│   ├── logger.ts      # copied from assets/typescript/logger.ts
│   ├── paths.ts       # Node only: ~/.<package> (assets/typescript/paths.ts)
│   └── runtime.ts     # export const TIMEZONE = "America/Bogota";
├── <layer>/
└── lib/
```

- Root `package.json`: `"private": true` and `"packageManager": "pnpm@<version>"`.
  `pnpm-workspace.yaml` lists `src/*`.
- Subsystem `package.json` files declare no `version`; the version comes from `VERSION`.
  `assets/typescript/vite.config.ts` injects it as `__APP_VERSION__`; declare it with
  `declare const __APP_VERSION__: string;`.
- Commands: `pnpm install`, `pnpm -r test`, `pnpm exec tsc --noEmit`, `pnpm exec vite build`.
- A Node program keeps its data in `~/.<package>`; call `ensureDirs()` once at startup. Browser
  code stores nothing on disk. Until the program is production-ready, tests and manual runs set
  `<PACKAGE>_HOME` to a temporary directory, so they never touch the real home.
- TSDoc on exported symbols. No `any` without a comment explaining why.
- `logger.ts` imports `./runtime.ts`: always create it beside the logger.
