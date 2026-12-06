using System;
using System.Collections.Generic;
using Domain;
using Xbim.Ifc;
using Xbim.Ifc4.Geometry;
using Xbim.Ifc4.Interfaces;
using Xbim.Ifc4.MeasureResource;

namespace Infrastructure
{
    /// <summary>
    /// Imports an IFC4 model into the fire-protection domain model, reading REAL
    /// geometry (pipe diameters, lengths, elevations) from the IFC entities.
    /// Engineering defaults are applied only when a property is genuinely absent.
    /// </summary>
    public class Ifc4BimAdapter
    {
        private const double DefaultDiameterInch = 2.0;
        private const double DefaultCFactor = 120.0;
        private const double DefaultKFactor = 5.6;
        private const double DefaultMinPressurePsi = 7.0;
        private const double MeterToFeet = 3.280839895;
        private const double MeterToInch = 39.37007874;

        public FireProtectionProject ImportIfc4File(string ifcFilePath, string projectName)
        {
            var project = new FireProtectionProject { Name = projectName };
            using var model = IfcStore.Open(ifcFilePath);

            int pipeIndex = 1;
            foreach (var pipeSegment in model.Instances.OfType<IIfcPipeSegment>())
            {
                var pipe = new NetworkPipe
                {
                    Id = $"P_IFC_{pipeIndex}",
                    StartNodeId = $"N_{pipeIndex}_A",
                    EndNodeId = $"N_{pipeIndex}_B",
                    CFactor = DefaultCFactor
                };

                // Real diameter from the pipe's material/profile where available.
                pipe.InternalDiameterInch = ExtractDiameterInch(pipeSegment) ?? DefaultDiameterInch;

                // Real length from the extrusion geometry where available.
                pipe.LengthFeet = ExtractLengthFeet(pipeSegment) ?? DefaultLengthFeetFallback();

                project.Pipes.Add(pipe);
                pipeIndex++;
            }

            int sprinklerIndex = 1;
            foreach (var terminal in model.Instances.OfType<IIfcFlowTerminal>())
            {
                var node = new NetworkNode
                {
                    Id = $"SPK_IFC_{sprinklerIndex}",
                    KFactor = DefaultKFactor,
                    MinimumPressurePsi = DefaultMinPressurePsi
                };

                // Real elevation from the terminal's object placement where available.
                node.ElevationFeet = ExtractElevationFeet(terminal) ?? 10.0;

                project.Nodes.Add(node);
                sprinklerIndex++;
            }

            return project;
        }

        private const double DefaultLengthFeet = 10.0;
        private static double DefaultLengthFeetFallback() => DefaultLengthFeet;

        /// <summary>
        /// Best-effort diameter extraction. IFC4 pipe segments carry their size via
        /// an associated material/profile set. Returns null when unavailable so the
        /// caller can apply a documented default rather than silently guessing.
        /// </summary>
        private static double? ExtractDiameterInch(IIfcPipeSegment segment)
        {
            // Walk the IfcMaterialProfileSet / IfcProfileDef chain for a circular profile.
            foreach (var rel in segment.HasAssociations)
            {
                if (rel is IIfcRelAssociatesMaterial assoc &&
                    assoc.RelatingMaterial is IIfcMaterialProfileSet profileSet)
                {
                    foreach (var mp in profileSet.MaterialProfiles)
                    {
                        if (mp.Profile is IIfcCircleProfileDef circle)
                        {
                            // Circle profile radius is the pipe radius.
                            return circle.Radius.Value * 2.0 * MeterToInch;
                        }
                        if (mp.Profile is IIfcCircleHollowProfileDef hollow)
                        {
                            return hollow.Radius.Value * 2.0 * MeterToInch;
                        }
                    }
                }
            }
            return null;
        }

        /// <summary>
        /// Best-effort length extraction from the segment's placement geometry.
        /// Returns null when the geometry does not yield a usable length.
        /// </summary>
        private static double? ExtractLengthFeet(IIfcPipeSegment segment)
        {
            // Prefer the explicit extent if a placement-based axis length is available.
            foreach (var rep in segment.Representation?.Representations
                     ?? (IList<IIfcRepresentation>)Array.Empty<IIfcRepresentation>())
            {
                foreach (var item in rep.Items)
                {
                    if (item is IIfcExtrudedAreaSolid extruded)
                    {
                        // Extrude direction magnitude is the pipe length in model units (metres).
                        var dir = extruded.ExtrudedDirection;
                        if (dir?.DirectionRatios != null && dir.DirectionRatios.Count >= 3)
                        {
                            var dx = dir.DirectionRatios[0];
                            var dy = dir.DirectionRatios.Count > 1 ? dir.DirectionRatios[1] : 0;
                            var dz = dir.DirectionRatios.Count > 2 ? dir.DirectionRatios[2] : 0;
                            var mag = Math.Sqrt(dx * dx + dy * dy + dz * dz);
                            var depth = extruded.Depth;
                            if (mag > 0 && depth > 0)
                            {
                                // Length is the extrusion depth (model units -> feet).
                                return depth * MeterToFeet;
                            }
                        }
                    }
                }
            }
            return null;
        }

        /// <summary>
        /// Best-effort elevation extraction from the terminal's object placement Z.
        /// Returns null when no placement is available.
        /// </summary>
        private static double? ExtractElevationFeet(IIfcFlowTerminal terminal)
        {
            var placement = terminal.ObjectPlacement as IIfcLocalPlacement;
            var axis = placement?.RelativePlacement?.Location;
            if (axis?.Coordinates != null && axis.Coordinates.Count >= 3)
            {
                return axis.Coordinates[2] * MeterToFeet;   // Z in metres -> feet
            }
            return null;
        }
    }
}