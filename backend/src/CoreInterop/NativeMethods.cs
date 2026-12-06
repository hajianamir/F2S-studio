// AUTO-GENERATED FILE - DO NOT EDIT BY HAND.
//
// Source: core/include/fire_protection/c_api.h  (FP_ABI_VERSION 2)
// Generator: scripts/generate_native_methods.js
//
// Regenerate with:  node scripts/generate_native_methods.js
// CI enforces this with --check. Editing this file by hand will be overwritten,
// and a signature that has drifted from the header will not be caught until
// runtime as a marshalling failure or a corrupt stack.

using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace CoreInterop
{
    /// <summary>
    /// P/Invoke bindings to the fire_protection_core C ABI (version 2).
    /// Bindings use .NET 8 LibraryImport so the marshaler is source-generated at
    /// compile time instead of reflectively resolved at first call.
    /// </summary>
    public static partial class NativeMethods
    {
#if WINDOWS
        private const string LibName = "fire_protection_core";
#else
        private const string LibName = "libfire_protection_core";
#endif

        public const int AbiVersion = 2;

        /// <summary>Managed binding for fp_abi_version( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        public static partial int AbiVersionNative();

        /// <summary>Managed binding for fp_abi_version_string( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.SysInt)]
        public static partial IntPtr AbiVersionString();

        /// <summary>Managed binding for fp_gpm_to_lpm( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        public static partial double GpmToLpm(double gpm);

        /// <summary>Managed binding for fp_lpm_to_gpm( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        public static partial double LpmToGpm(double lpm);

        /// <summary>Managed binding for fp_psi_to_bar( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        public static partial double PsiToBar(double psi);

        /// <summary>Managed binding for fp_bar_to_psi( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        public static partial double BarToPsi(double bar);

        /// <summary>Managed binding for fp_calculate_hazen_williams_loss( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        public static partial double CalculateHazenWilliamsLoss(double flowGpm, double lengthFt, double cFactor, double diameterInch);

        /// <summary>Managed binding for fp_calculate_sprinkler_flow( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        public static partial double CalculateSprinklerFlow(double kFactor, double pressurePsi);

        /// <summary>Managed binding for fp_solve_hydraulic_network_json( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.SysInt)]
        public static partial IntPtr SolveHydraulicNetworkJson([MarshalAs(UnmanagedType.LPUTF8Str)] string inputJson);

        /// <summary>Managed binding for fp_calculate_nac_voltage_drop_json( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.SysInt)]
        public static partial IntPtr CalculateNacVoltageDropJson([MarshalAs(UnmanagedType.LPUTF8Str)] string inputJson);

        /// <summary>Managed binding for fp_calculate_battery_capacity_json( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.SysInt)]
        public static partial IntPtr CalculateBatteryCapacityJson([MarshalAs(UnmanagedType.LPUTF8Str)] string inputJson);

        /// <summary>Managed binding for fp_calculate_pump_operating_point_json( ... ).</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        [return: MarshalAs(UnmanagedType.SysInt)]
        public static partial IntPtr CalculatePumpOperatingPointJson([MarshalAs(UnmanagedType.LPUTF8Str)] string inputJson);

        /// <summary>Release a buffer the native core allocated. Takes the raw pointer.</summary>
        [LibraryImport(LibName, CallingConvention = CallingConvention.Cdecl)]
        public static partial void fp_free_string(IntPtr str);

        /// <summary>
        /// Throws at first use when the native library on disk was built against a
        /// different FP_ABI_VERSION than this assembly. Prevents a silently wrong
        /// result from a stale DLL shipping with a newer or older backend.
        /// </summary>
        [ModuleInitializer]
        internal static void VerifyAbiVersion()
        {
            int loaded = AbiVersionNative();
            if (loaded != 2)
            {
                throw new InvalidOperationException(
                    $"fire_protection_core reports ABI version {loaded} but these bindings expect 2. "
                    + "Rebuild the native core or regenerate NativeMethods.cs.");
            }
        }

        /// <summary>Free a string the native core allocated for a JSON result.</summary>
        public static string MarshalAndFree(IntPtr ptr)
        {
            if (ptr == IntPtr.Zero) return string.Empty;
            try
            {
                return Marshal.PtrToStringAnsi(ptr) ?? string.Empty;
            }
            finally
            {
                fp_free_string(ptr);
            }
        }

        /// <summary>
        /// Convenience wrappers for the JSON pipeline: marshal the input string,
        /// copy the returned buffer, then free the native allocation.
        /// </summary>
        /// <summary>Marshal in, copy out, free the native buffer.</summary>
        public static string SolveHydraulicNetworkJsonSafe(string inputJson)
        {
            IntPtr raw = SolveHydraulicNetworkJson(inputJson);
            return MarshalAndFree(raw);
        }

        /// <summary>Marshal in, copy out, free the native buffer.</summary>
        public static string CalculateNacVoltageDropJsonSafe(string inputJson)
        {
            IntPtr raw = CalculateNacVoltageDropJson(inputJson);
            return MarshalAndFree(raw);
        }

        /// <summary>Marshal in, copy out, free the native buffer.</summary>
        public static string CalculateBatteryCapacityJsonSafe(string inputJson)
        {
            IntPtr raw = CalculateBatteryCapacityJson(inputJson);
            return MarshalAndFree(raw);
        }

        /// <summary>Marshal in, copy out, free the native buffer.</summary>
        public static string CalculatePumpOperatingPointJsonSafe(string inputJson)
        {
            IntPtr raw = CalculatePumpOperatingPointJson(inputJson);
            return MarshalAndFree(raw);
        }

    }
}
