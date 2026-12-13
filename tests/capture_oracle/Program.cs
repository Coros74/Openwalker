using PKHeX.Core;

if (args.Length != 1) return 2;
int successes = 0, failures = 0;
foreach (var path in Directory.EnumerateFiles(args[0], "*.pk4"))
{
    var pk = new PK4(File.ReadAllBytes(path));
    var analysis = new LegalityAnalysis(pk);
    if (analysis.Valid && analysis.EncounterMatch is EncounterStatic4Pokewalker)
        successes++;
    else
    {
        failures++;
        Console.Error.WriteLine($"{Path.GetFileName(path)} species={pk.Species}: {analysis.Report()}");
    }
}
Console.WriteLine($"Independent PKHeX oracle: {successes} accepted as native Pokéwalker encounters, {failures} rejected.");
return failures == 0 && successes == 162 ? 0 : 1;
