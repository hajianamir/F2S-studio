#!/usr/bin/env node
/**
 * Generate backend/src/CoreInterop/NativeMethods.cs from the single source of
 * truth: core/include/fire_protection/c_api.h
 *
 * Why generate instead of hand-maintain:
 *   The C ABI is a contract. Hand-written DllImport declarations drift from it
 *   (a wrong calling convention, a dropped parameter, a changed return type) and
 *   the failure surfaces at runtime as a corrupt stack or a marshalling exception.
 *   Generating the managed declarations from the header makes signature drift a
 *   compile-time problem, and this script fails loudly if the header changes in a
 *   way the generator does not yet understand.
 *
 * Usage:  node scripts/generate_native_methods.js [--check]
 *   --check   regenerate into a temp buffer and exit non-zero if the committed
 *             file differs. Use this in CI to catch a stale generated file.
 *
 * Run from the repository root:
 *   node scripts/generate_native_methods.js
 */
'use strict';

const fs = require('fs');
const path = require('path');

const HEADER_PATH = path.resolve(__dirname, '..', 'core', 'include', 'fire_protection', 'c_api.h');
const OUTPUT_PATH = path.resolve(__dirname, '..', 'backend', 'src', 'CoreInterop', 'NativeMethods.cs');

// C declaration -> managed type mapping for the subset the ABI actually uses.
// Anything outside this table is a deliberate gap: report it rather than guess.
const C_RETURN_TYPES = {
  'int':          { cs: 'int',              native: '[MaybeNullWhen(false)] int' },
  'double':       { cs: 'double',           native: 'double' },
  'const char*':  { cs: 'IntPtr',           native: 'IntPtr' },
  'void':         { cs: 'void',             native: 'void' },
};

const C_PARAM_TYPES = {
  'double':       { cs: 'double',           native: 'double' },
  'int':          { cs: 'int',              native: 'int' },
  'const char*':  { cs: 'string',           native: 'string' },
};

const MARSHALL = 'LibraryImportAttribute', CONV = 'LibraryImportAttribute';

function parseHeader(text) {
  const versionMatch = text.match(/^#define\s+FP_ABI_VERSION\s+(\d+)/m);
  if (!versionMatch) throw new Error('c_api.h does not define FP_ABI_VERSION');
  const abiVersion = Number(versionMatch[1]);

  const decls = [];
  // Match "FP_API <type> <name>( ... );". Capture the WHOLE return type token,
  // which may be "int", "double", "void" or "const char*" (asterisk included).
  // One group for a pointer type, one for a bare word - the pointer group is
  // tried first, so "const char*" is never half-consumed.
  const re = /FP_API\s+(const\s+\w+\s*\*|\w+)\s+(fp_\w+)\s*\(([^)]*)\)\s*;/g;
  let m;
  while ((m = re.exec(text)) !== null) {
    const rawType = m[1].replace(/\s+/g, ' ').trim();
    const name = m[2];
    const rawParams = m[3].trim();

    if (!C_RETURN_TYPES[rawType]) {
      throw new Error(`c_api.h declares ${name} returning "${rawType}" which the generator does not know. Add it to C_RETURN_TYPES.`);
    }
    const params = [];
    if (rawParams !== '' && rawParams !== 'void') {
      for (const p of rawParams.split(',')) {
        const decl = p.replace(/\s+/g, ' ').trim();
        // Split type from the (optional) parameter name.
        const pm = decl.match(/^(const char\*|double|int|void)\s*(\w+)?$/);
        if (!pm) throw new Error(`Parameter "${decl}" of ${name} is not understood. Extend the type table.`);
        const type = pm[1];
        const pname = pm[2] || 'value';
        if (!C_PARAM_TYPES[type]) {
          throw new Error(`Parameter type "${type}" of ${name} is not in C_PARAM_TYPES.`);
        }
        params.push({ type, name: pname });
      }
    }
    decls.push({ name, returnType: rawType, params });
  }
  if (decls.length === 0) throw new Error('Parsed zero fp_* declarations - the regex is stale.');
  return { abiVersion, decls };
}

function pascal(name) {
  // fp_calculate_hazen_williams_loss -> CalculateHazenWilliamsLoss
  return name.replace(/^fp_/, '').split('_').map(s => s.charAt(0).toUpperCase() + s.slice(1)).join('');
}

function camel(name, suffix) {
  const p = pascal(name);
  return p.charAt(0).toLowerCase() + p.slice(1) + (suffix || '');
}

function generate({ abiVersion, decls }) {
  const L = [];
  L.push('// AUTO-GENERATED FILE - DO NOT EDIT BY HAND.');
  L.push('//');
  L.push(`// Source: core/include/fire_protection/c_api.h  (FP_ABI_VERSION ${abiVersion})`);
  L.push('// Generator: scripts/generate_native_methods.js');
  L.push('//');
  L.push('// Regenerate with:  node scripts/generate_native_methods.js');
  L.push('// CI enforces this with --check. Editing this file by hand will be overwritten,');
  L.push('// and a signature that has drifted from the header will not be caught until');
  L.push('// runtime as a marshalling failure or a corrupt stack.');
  L.push('');
  L.push('using System;');
  L.push('using System.Runtime.CompilerServices;');
  L.push('using System.Runtime.InteropServices;');
  L.push('');
  L.push('namespace CoreInterop');
  L.push('{');
  L.push('    /// <summary>');
  L.push(`    /// P/Invoke bindings to the fire_protection_core C ABI (version ${abiVersion}).`);
  L.push('    /// Bindings use .NET 8 LibraryImport so the marshaler is source-generated at');
  L.push('    /// compile time instead of reflectively resolved at first call.');
  L.push('    /// </summary>');
  L.push('    public static partial class NativeMethods');
  L.push('    {');
  L.push('#if WINDOWS');
  L.push('        private const string LibName = "fire_protection_core";');
  L.push('#else');
  L.push('        private const string LibName = "libfire_protection_core";');
  L.push('#endif');
  L.push('');
  L.push(`        public const int AbiVersion = ${abiVersion};`);
  L.push('');
  // Managed names that would collide with each other or with the ABI constant.
  // fp_abi_version() and the AbiVersion const both want "AbiVersion", so the
  // native import is suffixed with "Native".
  const RESERVED = new Set(['AbiVersion']);
  const used = new Set();
  const nameFor = (fpName) => {
    let n = pascal(fpName);
    if (RESERVED.has(n) || used.has(n)) n += 'Native';
    used.add(n);
    return n;
  };
  // A returned const char* is a raw pointer the caller frees; it must NEVER be
  // marshalled as LPStr (that would copy and leak the native allocation), and a
  // string PARAMETER to fp_free_string must be the raw pointer, not a managed
  // string. Both are handled explicitly below.
  const returnsOwnedString = (d) =>
    d.returnType === 'const char*' && d.name !== 'fp_free_string';
  const isFreeString = (d) => d.name === 'fp_free_string';

  for (const d of decls) {
    const managedName = nameFor(d.name);
    if (isFreeString(d)) {
      L.push('        /// <summary>Release a buffer the native core allocated. Takes the raw pointer.</summary>');
      L.push('        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]');
      L.push('        public static partial void fp_free_string(IntPtr str);');
      L.push('');
      continue;
    }
    const managedParams = d.params.map(p => {
      if (p.type === 'const char*') {
        return `[MarshalAs(UnmanagedType.LPUTF8Str)] string ${camel(p.name)}`;
      }
      return `${C_PARAM_TYPES[p.type].cs} ${camel(p.name)}`;
    }).join(', ');
    L.push(`        /// <summary>Managed binding for ${d.name}( ... ).</summary>`);
    L.push(`        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]`);
    if (returnsOwnedString(d)) {
      L.push('        [return: MarshalAs(UnmanagedType.SysInt)]');
    }
    L.push(`        public static partial ${C_RETURN_TYPES[d.returnType].cs} ${managedName}(${managedParams});`);
    L.push('');
  }
  // ABI self-check that fails at startup if the loaded DLL does not match.
  L.push('        /// <summary>');
  L.push('        /// Throws at first use when the native library on disk was built against a');
  L.push('        /// different FP_ABI_VERSION than this assembly. Prevents a silently wrong');
  L.push('        /// result from a stale DLL shipping with a newer or older backend.');
  L.push('        /// </summary>');
  L.push('        [ModuleInitializer]');
  L.push('        internal static void VerifyAbiVersion()');
  L.push('        {');
  L.push('            int loaded = AbiVersionNative();');
  L.push(`            if (loaded != ${abiVersion})`);
  L.push('            {');
  L.push(`                throw new InvalidOperationException(`);
  L.push(`                    $"fire_protection_core reports ABI version {loaded} but these bindings expect ${abiVersion}. "`);
  L.push('                    + "Rebuild the native core or regenerate NativeMethods.cs.");');
  L.push('            }');
  L.push('        }');
  L.push('');
  L.push('        /// <summary>Free a string the native core allocated for a JSON result.</summary>');
  L.push('        public static string MarshalAndFree(IntPtr ptr)');
  L.push('        {');
  L.push('            if (ptr == IntPtr.Zero) return string.Empty;');
  L.push('            try');
  L.push('            {');
  L.push('                return Marshal.PtrToStringAnsi(ptr) ?? string.Empty;');
  L.push('            }');
  L.push('            finally');
  L.push('            {');
  L.push('                fp_free_string(ptr);');
  L.push('            }');
  L.push('        }');
  L.push('');
  L.push('        /// <summary>');
  L.push('        /// Convenience wrappers for the JSON pipeline: marshal the input string,');
  L.push('        /// copy the returned buffer, then free the native allocation.');
  L.push('        /// </summary>');
  for (const d of decls) {
    if (d.returnType !== 'const char*' || d.name.endsWith('_string') || d.name === 'fp_free_string') continue;
    const managedName = pascal(d.name);
    L.push(`        /// <summary>Marshal in, copy out, free the native buffer.</summary>`);
    L.push(`        public static string ${managedName + 'Safe'}(string inputJson)`);
    L.push('        {');
    L.push(`            IntPtr raw = ${managedName}(inputJson);`);
    L.push('            return MarshalAndFree(raw);');
    L.push('        }');
    L.push('');
  }
  L.push('    }');
  L.push('}');
  return L.join('\n') + '\n';
}

function main() {
  const check = process.argv.includes('--check');
  const text = fs.readFileSync(HEADER_PATH, 'utf8');
  const parsed = parseHeader(text);
  const generated = generate(parsed);
  if (check) {
    let existing = null;
    try { existing = fs.readFileSync(OUTPUT_PATH, 'utf8'); } catch { /* absent */ }
    if (existing !== generated) {
      console.error(`NativeMethods.cs is STALE. Run: node scripts/generate_native_methods.js`);
      console.error(`  header: ${HEADER_PATH}`);
      console.error(`  output: ${OUTPUT_PATH}`);
      process.exit(1);
    }
    console.log(`NativeMethods.cs is up to date (${parsed.decls.length} bindings, ABI v${parsed.abiVersion}).`);
    return;
  }
  fs.writeFileSync(OUTPUT_PATH, generated);
  console.log(`Wrote ${OUTPUT_PATH} (${parsed.decls.length} bindings, ABI v${parsed.abiVersion}).`);
}

main();
