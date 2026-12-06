using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Serialization;
using CoreInterop;
using Domain;
using Infrastructure;
using Microsoft.AspNetCore.Builder;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;

var builder = WebApplication.CreateSlimBuilder(args);

builder.Services.ConfigureHttpJsonOptions(options =>
{
    options.SerializerOptions.TypeInfoResolverChain.Insert(0, AppJsonSerializerContext.Default);
});

var app = builder.Build();

var calculationJobs = new ConcurrentDictionary<string, CalculationJobResult>();

// Healthcheck
app.MapGet("/api/health", () => Results.Ok(new HealthResponse { Status = "Healthy", Timestamp = DateTime.UtcNow }));

// Multi-Standard Compliance Rule Verification Endpoint (NFPA 13, EN 12845, BS 9251)
// NOTE: these rule checks are a lightweight subset. The authoritative rule sets live
// in core/rules/*.json and are evaluated by the native RuleEngine; wire that JSON
// interop in for full multi-standard coverage.
app.MapGet("/api/rules/evaluate", (string standard, double coverageAreaSqFt, double pipeVelocityFps, double minPressurePsi) =>
{
    var evaluatedRules = new List<RuleEvaluationResult>();

    if (standard.Equals("EN12845", StringComparison.OrdinalIgnoreCase))
    {
        evaluatedRules.Add(new RuleEvaluationResult { RuleId = "EN12845-2020-13.2.1", IsCompliant = coverageAreaSqFt <= 226.0, Description = "Max coverage area <= 226 sq ft" });
        evaluatedRules.Add(new RuleEvaluationResult { RuleId = "EN12845-2020-13.2.2", IsCompliant = pipeVelocityFps <= 32.8, Description = "Max pipe velocity <= 32.8 ft/s" });
        evaluatedRules.Add(new RuleEvaluationResult { RuleId = "EN12845-2020-13.3.1", IsCompliant = minPressurePsi >= 7.25, Description = "Min operating pressure >= 7.25 psi" });
    }
    else if (standard.Equals("BS9251", StringComparison.OrdinalIgnoreCase))
    {
        evaluatedRules.Add(new RuleEvaluationResult { RuleId = "BS9251-2021-5.1.1", IsCompliant = coverageAreaSqFt <= 193.0, Description = "Max coverage area <= 193 sq ft" });
        evaluatedRules.Add(new RuleEvaluationResult { RuleId = "BS9251-2021-5.2.3", IsCompliant = minPressurePsi >= 7.0, Description = "Min operating pressure >= 7.0 psi" });
    }
    else // Default NFPA 13
    {
        evaluatedRules.Add(new RuleEvaluationResult { RuleId = "NFPA13-2022-8.6.2.1", IsCompliant = coverageAreaSqFt <= 225.0, Description = "Max coverage area <= 225 sq ft" });
        evaluatedRules.Add(new RuleEvaluationResult { RuleId = "NFPA13-2022-10.2.2", IsCompliant = pipeVelocityFps <= 32.0, Description = "Max pipe velocity <= 32.0 ft/s" });
        evaluatedRules.Add(new RuleEvaluationResult { RuleId = "NFPA13-2022-10.2.1", IsCompliant = minPressurePsi >= 7.0, Description = "Min operating pressure >= 7.0 psi" });
    }

    return Results.Ok(new MultiStandardEvaluationResponse
    {
        Standard = standard,
        EvaluatedRules = evaluatedRules
    });
});

// Hydraulic calculation endpoint via C++ P/Invoke.
// Serialises the real project network (Nodes + Pipes) into the C API's JSON
// contract so the native engine computes on the actual project, not a stub.
app.MapPost("/api/hydraulics/calculate", (FireProtectionProject proj) =>
{
    string jobId = Guid.NewGuid().ToString();

    var nodes = proj.Nodes.Select(n => new HydraulicNodeJson
    {
        Id = n.Id,
        ElevationFt = n.ElevationFeet,
        KFactor = n.KFactor,
        MinPressurePsi = n.MinimumPressurePsi,
        FixedDemandGpm = n.FixedDemandGpm,
        IsSource = n.IsSource
    }).ToList();

    var pipes = proj.Pipes.Select(p => new HydraulicPipeJson
    {
        Id = p.Id,
        Start = p.StartNodeId,
        End = p.EndNodeId,
        DiameterInch = p.InternalDiameterInch,
        LengthFt = p.LengthFeet,
        CFactor = p.CFactor,
        FittingLengthFt = p.FittingEquivalentLengthFeet
    }).ToList();

    var request = new HydraulicNetworkRequestJson
    {
        Solver = "tree",
        Formula = "hazen_williams",
        Nodes = nodes,
        Pipes = pipes
    };

    string inputJson = JsonSerializer.Serialize(request,
        AppJsonSerializerContext.Default.HydraulicNetworkRequestJson);
    string resultJson = NativeMethods.SolveHydraulicNetworkJsonSafe(inputJson);

    var jobRes = new CalculationJobResult { JobId = jobId, Status = "Completed", Result = resultJson };
    calculationJobs[jobId] = jobRes;
    return Results.Ok(new JobDispatchResponse { JobId = jobId, Status = "Completed", PollingUrl = $"/api/jobs/{jobId}" });
});

// Job polling endpoint
app.MapGet("/api/jobs/{jobId}", (string jobId) =>
{
    if (calculationJobs.TryGetValue(jobId, out var jobInfo))
    {
        return Results.Ok(jobInfo);
    }
    return Results.NotFound();
});

// Unit conversion endpoint
app.MapGet("/api/units/gpm-to-lpm", (double gpm) =>
{
    double lpmVal = NativeMethods.GpmToLpm(gpm);
    return Results.Ok(new UnitConversionResponse { Gpm = gpm, Lpm = lpmVal });
});

// MEP Spatial Clash Detection Endpoint.
// The native ClashEngine computes real BVH-accelerated interference volumes, but a
// JSON interop binding for it is not yet exposed. Rather than return a fabricated
// hard-coded clash, this endpoint reports an explicit not-implemented status.
app.MapPost("/api/clash/detect", (ClashDetectionRequest req) =>
{
    return Results.Json(new
    {
        status = "NotImplemented",
        message = "Clash detection requires the fire/MEP element lists. The native " +
                  "ClashEngine computes real BVH interference volumes; a JSON interop " +
                  "binding for it is pending. No fabricated results are returned."
    }, statusCode: 501);
});

// NFPA 13 Chapter 18 Seismic Sway Bracing Endpoint.
// C_p = 0.5 * S_ds * I_p (no fabricated cap) - must match seismic_bracing.cpp.
app.MapPost("/api/seismic/calculate", (SeismicBraceRequest req) =>
{
    double cp = 0.5 * req.ShortPeriodSpectralAccelerationSds * req.ComponentImportanceFactorIp;
    double fpw = cp * req.TotalPipeWeightLbs;
    double rad = req.BraceAngleDegrees * (Math.PI / 180.0);
    double sinAngle = Math.Sin(rad);
    bool angleValid = sinAngle > 1e-6;
    double loadLbs = angleValid ? fpw / sinAngle : 0.0;
    bool inputValid = req.ShortPeriodSpectralAccelerationSds > 0 &&
                      req.ComponentImportanceFactorIp > 0 &&
                      req.TotalPipeWeightLbs > 0 && angleValid;

    return Results.Ok(new SeismicBraceResponse
    {
        SeismicCoefficientCp = cp,
        HorizontalForceFpwLbs = fpw,
        RequiredBraceLoadLbs = loadLbs,
        InputValid = inputValid,
        // No fabricated brace catalogue: sway-brace ratings come from the
        // manufacturer's UL/FM listing and must be selected against that listing.
        RecommendedBraceType = "Select per manufacturer UL/FM listed sway brace load rating"
    });
});

app.Run();

public class HealthResponse
{
    public string Status { get; set; } = string.Empty;
    public DateTime Timestamp { get; set; }
}

public class UnitConversionResponse
{
    public double Gpm { get; set; }
    public double Lpm { get; set; }
}

public class JobDispatchResponse
{
    public string JobId { get; set; } = string.Empty;
    public string Status { get; set; } = string.Empty;
    public string PollingUrl { get; set; } = string.Empty;
}

public class CalculationJobResult
{
    public string JobId { get; set; } = string.Empty;
    public string Status { get; set; } = string.Empty;
    public string Result { get; set; } = string.Empty;
}

public class RuleEvaluationResult
{
    public string RuleId { get; set; } = string.Empty;
    public bool IsCompliant { get; set; }
    public string Description { get; set; } = string.Empty;
}

public class MultiStandardEvaluationResponse
{
    public string Standard { get; set; } = string.Empty;
    public List<RuleEvaluationResult> EvaluatedRules { get; set; } = new();
}

public class ClashDetectionRequest
{
    public double ClearanceToleranceFt { get; set; } = 0.1;
}

// JSON contracts for the native hydraulic C API interop.
public class HydraulicNodeJson
{
    [JsonPropertyName("id")] public string Id { get; set; } = string.Empty;
    [JsonPropertyName("elevation_ft")] public double ElevationFt { get; set; }
    [JsonPropertyName("k_factor")] public double KFactor { get; set; }
    [JsonPropertyName("min_pressure_psi")] public double MinPressurePsi { get; set; }
    [JsonPropertyName("fixed_demand_gpm")] public double FixedDemandGpm { get; set; }
    [JsonPropertyName("is_source")] public bool IsSource { get; set; }
}

public class HydraulicPipeJson
{
    [JsonPropertyName("id")] public string Id { get; set; } = string.Empty;
    [JsonPropertyName("start")] public string Start { get; set; } = string.Empty;
    [JsonPropertyName("end")] public string End { get; set; } = string.Empty;
    [JsonPropertyName("diameter_inch")] public double DiameterInch { get; set; }
    [JsonPropertyName("length_ft")] public double LengthFt { get; set; }
    [JsonPropertyName("c_factor")] public double CFactor { get; set; } = 120.0;
    [JsonPropertyName("fitting_length_ft")] public double FittingLengthFt { get; set; }
}

public class HydraulicNetworkRequestJson
{
    [JsonPropertyName("solver")] public string Solver { get; set; } = "tree";
    [JsonPropertyName("formula")] public string Formula { get; set; } = "hazen_williams";
    [JsonPropertyName("nodes")] public List<HydraulicNodeJson> Nodes { get; set; } = new();
    [JsonPropertyName("pipes")] public List<HydraulicPipeJson> Pipes { get; set; } = new();
}

public class SeismicBraceRequest
{
    public double ShortPeriodSpectralAccelerationSds { get; set; } = 1.0;
    public double ComponentImportanceFactorIp { get; set; } = 1.5;
    public double TotalPipeWeightLbs { get; set; } = 1000.0;
    public double BraceAngleDegrees { get; set; } = 45.0;
}

public class SeismicBraceResponse
{
    public double SeismicCoefficientCp { get; set; }
    public double HorizontalForceFpwLbs { get; set; }
    public double RequiredBraceLoadLbs { get; set; }
    public bool InputValid { get; set; }
    public string RecommendedBraceType { get; set; } = string.Empty;
}

[JsonSerializable(typeof(HealthResponse))]
[JsonSerializable(typeof(SeismicBraceRequest))]
[JsonSerializable(typeof(SeismicBraceResponse))]
[JsonSerializable(typeof(ClashDetectionRequest))]
[JsonSerializable(typeof(HydraulicNetworkRequestJson))]
[JsonSerializable(typeof(UnitConversionResponse))]
[JsonSerializable(typeof(JobDispatchResponse))]
[JsonSerializable(typeof(CalculationJobResult))]
[JsonSerializable(typeof(MultiStandardEvaluationResponse))]
[JsonSerializable(typeof(RuleEvaluationResult))]
[JsonSerializable(typeof(List<RuleEvaluationResult>))]
[JsonSerializable(typeof(FireProtectionProject))]
[JsonSerializable(typeof(NetworkNode))]
[JsonSerializable(typeof(NetworkPipe))]
internal partial class AppJsonSerializerContext : JsonSerializerContext
{
}