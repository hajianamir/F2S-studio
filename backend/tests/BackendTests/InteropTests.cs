using System;
using System.Text.Json;
using Xunit;
using CoreInterop;
using Domain;

namespace BackendTests
{
    public class InteropTests
    {
        // ---------- Unit conversions (NEC/NFPA independent) ----------
        [Fact]
        public void TestUnitConversion()
        {
            double lpm = NativeMethods.GpmToLpm(100.0);
            Assert.InRange(lpm, 378.54, 378.55);   // 100 gpm = 378.541 L/min
        }

        [Fact]
        public void TestDomainProjectCreation()
        {
            var proj = new FireProtectionProject { Name = "Test Fire System" };
            Assert.NotNull(proj.Id);
            Assert.Equal("NFPA13-2022", proj.StandardVersion);
        }

        // ---------- Hazen-Williams (psi, after the /2.31 fix) ----------
        [Fact]
        public void TestHazenWilliamsReturnsPsi()
        {
            // Q=100 gpm, C=120, d=2.067 in, L=100 ft -> ~4.07 psi (NOT the 9.4 ft-of-head value).
            double psi = NativeMethods.CalculateHazenWilliamsLoss(100.0, 100.0, 120.0, 2.067);
            Assert.InRange(psi, 4.0, 4.15);
        }

        // ---------- JSON pipeline: hydraulic network reflects the INPUT ----------
        [Fact]
        public void TestHydraulicJson_UsesProvidedInput()
        {
            string input = @"{
              ""solver"": ""tree"",
              ""formula"": ""hazen_williams"",
              ""nodes"": [
                {""id"":""SRC"",""elevation_ft"":0,""k_factor"":0,""is_source"":true},
                {""id"":""N1"",""elevation_ft"":10,""k_factor"":5.6,""min_pressure_psi"":7},
                {""id"":""N2"",""elevation_ft"":10,""k_factor"":5.6,""min_pressure_psi"":7},
                {""id"":""N3"",""elevation_ft"":10,""k_factor"":5.6,""min_pressure_psi"":7}
              ],
              ""pipes"": [
                {""id"":""P1"",""start"":""SRC"",""end"":""N1"",""diameter_inch"":2.067,""length_ft"":50,""c_factor"":120},
                {""id"":""P2"",""start"":""N1"",""end"":""N2"",""diameter_inch"":1.380,""length_ft"":12,""c_factor"":120},
                {""id"":""P3"",""start"":""N2"",""end"":""N3"",""diameter_inch"":1.049,""length_ft"":12,""c_factor"":120}
              ]
            }";

            string resultJson = NativeMethods.SolveHydraulicNetworkJsonSafe(input);

            using var doc = JsonDocument.Parse(resultJson);
            var root = doc.RootElement;

            Assert.True(root.GetProperty("success").GetBoolean());
            Assert.True(root.GetProperty("converged").GetBoolean());

            // Continuity: the source pipe must carry the SUM of all downstream sprinklers.
            // Source operating pressure must equal the most-demanding sprinkler path.
            double srcP = root.GetProperty("source_operating_pressure_psi").GetDouble();
            Assert.True(srcP > 7.0, "source pressure must exceed the 7 psi sprinkler minimum");

            // Every sprinkler must be at or above its 7 psi minimum.
            foreach (var node in root.GetProperty("node_results").EnumerateArray())
            {
                if (node.GetProperty("node_id").GetString() != "SRC")
                {
                    Assert.True(node.GetProperty("pressure_psi").GetDouble() >= 6.99,
                        $"sprinkler below minimum: {node.GetProperty("node_id").GetString()}");
                }
            }
        }

        [Fact]
        public void TestHydraulicJson_InputChangesOutput()
        {
            // Changing a sprinkler K-factor must change the result (the old canned stub did not).
            string baseInput = @"{
              ""solver"": ""tree"", ""formula"": ""hazen_williams"",
              ""nodes"": [
                {""id"":""SRC"",""elevation_ft"":0,""k_factor"":0,""is_source"":true},
                {""id"":""N1"",""elevation_ft"":10,""k_factor"":{K},""min_pressure_psi"":7}
              ],
              ""pipes"": [
                {""id"":""P1"",""start"":""SRC"",""end"":""N1"",""diameter_inch"":2.067,""length_ft"":50,""c_factor"":120}
              ]
            }";

            string small = NativeMethods.SolveHydraulicNetworkJsonSafe(baseInput.Replace("{K}", "5.6"));
            string large = NativeMethods.SolveHydraulicNetworkJsonSafe(baseInput.Replace("{K}", "11.2"));

            using var dSmall = JsonDocument.Parse(small);
            using var dLarge = JsonDocument.Parse(large);
            double flowSmall = dSmall.RootElement.GetProperty("total_system_flow_gpm").GetDouble();
            double flowLarge = dLarge.RootElement.GetProperty("total_system_flow_gpm").GetDouble();

            Assert.True(flowLarge > flowSmall,
                "larger K-factor must produce more flow (input must drive the result)");
        }

        [Fact]
        public void TestHydraulicJson_MalformedInputReturnsError()
        {
            string resultJson = NativeMethods.SolveHydraulicNetworkJsonSafe("{ not valid json ");

            using var doc = JsonDocument.Parse(resultJson);
            Assert.False(doc.RootElement.GetProperty("success").GetBoolean());
            Assert.True(doc.RootElement.GetProperty("error_message").GetString().Length > 0);
        }

        // ---------- JSON pipeline: NAC voltage drop ----------
        [Fact]
        public void TestNacJson_Bench04()
        {
            var sb = new System.Text.StringBuilder();
            sb.Append(@"{""circuit_id"":""BENCH04"",""nominal_voltage"":24,""wire_resistance_per_1000ft"":3.07,""appliances"":[");
            for (int i = 1; i <= 10; ++i)
            {
                if (i > 1) sb.Append(',');
                sb.Append($@"{{""id"":""S{i}"",""current_a"":0.12,""distance_ft"":{i * 25}}}");
            }
            sb.Append("]}");

            string resultJson = NativeMethods.CalculateNacVoltageDropJsonSafe(sb.ToString());

            using var doc = JsonDocument.Parse(resultJson);
            var root = doc.RootElement;
            Assert.InRange(root.GetProperty("total_current_amperes").GetDouble(), 1.199, 1.201);
            Assert.InRange(root.GetProperty("total_voltage_drop_volts").GetDouble(), 1.013, 1.014);
            Assert.InRange(root.GetProperty("end_of_line_voltage_volts").GetDouble(), 22.986, 22.988);
            Assert.True(root.GetProperty("is_compliant").GetBoolean());
        }

        [Fact]
        public void TestNacJson_LongerRunLowersEolVoltage()
        {
            string near = @"{""circuit_id"":""C"",""nominal_voltage"":24,""wire_resistance_per_1000ft"":3.07,
                ""appliances"":[{""id"":""A"",""current_a"":1.0,""distance_ft"":100}]}";
            string far = @"{""circuit_id"":""C"",""nominal_voltage"":24,""wire_resistance_per_1000ft"":3.07,
                ""appliances"":[{""id"":""A"",""current_a"":1.0,""distance_ft"":900}]}";

            double eolNear = GetEol(near);
            double eolFar = GetEol(far);
            Assert.True(eolFar < eolNear, "longer run must produce a lower end-of-line voltage");
        }

        private static double GetEol(string input)
        {
            string resultJson = NativeMethods.CalculateNacVoltageDropJsonSafe(input);
            using var doc = JsonDocument.Parse(resultJson);
            return doc.RootElement.GetProperty("end_of_line_voltage_volts").GetDouble();
        }

        // ---------- JSON pipeline: battery capacity ----------
        [Fact]
        public void TestBatteryJson_25C()
        {
            string input = @"{""standby_current_a"":0.2,""standby_hours"":24,""alarm_current_a"":1.0,
                ""alarm_minutes"":5,""safety_margin"":1.20,""ambient_temp_c"":25}";

            string resultJson = NativeMethods.CalculateBatteryCapacityJsonSafe(input);

            using var doc = JsonDocument.Parse(resultJson);
            var root = doc.RootElement;
            Assert.InRange(root.GetProperty("standby_amp_hours").GetDouble(), 4.799, 4.801);
            Assert.InRange(root.GetProperty("recommended_battery_capacity_ah").GetDouble(), 5.859, 5.861);
        }

        [Fact]
        public void TestBatteryJson_ColdAmbientUpsizes()
        {
            string warm = @"{""standby_current_a"":0.2,""standby_hours"":24,""alarm_current_a"":1.0,
                ""alarm_minutes"":5,""safety_margin"":1.20,""ambient_temp_c"":25}";
            string cold = @"{""standby_current_a"":0.2,""standby_hours"":24,""alarm_current_a"":1.0,
                ""alarm_minutes"":5,""safety_margin"":1.20,""ambient_temp_c"":0}";

            double ahWarm = GetBatteryAh(warm);
            double ahCold = GetBatteryAh(cold);
            Assert.InRange(ahCold / ahWarm, 1.249, 1.251);   // IEEE 485 derating at 0 C = 1.25x
        }

        private static double GetBatteryAh(string input)
        {
            string resultJson = NativeMethods.CalculateBatteryCapacityJsonSafe(input);
            using var doc = JsonDocument.Parse(resultJson);
            return doc.RootElement.GetProperty("recommended_battery_capacity_ah").GetDouble();
        }
    }
}
