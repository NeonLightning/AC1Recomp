using UnityEngine;
using UnityEditor;

public static class AC1Smoke
{
    const string Flag = "AC1Smoke.Running";
    static double start;
    static int changes;
    static int previous;

    public static void Run()
    {
        SessionState.SetBool(Flag, true);
        EditorApplication.EnterPlaymode();
    }

    [InitializeOnLoadMethod]
    static void OnReload()
    {
        if (!SessionState.GetBool(Flag, false)) return;
        SessionState.SetBool(Flag, false);
        start = EditorApplication.timeSinceStartup;
        EditorApplication.update += Check;
    }

    static void Check()
    {
        if (EditorApplication.timeSinceStartup - start > 65) {
            Debug.LogError("AC1 smoke timed out");
            EditorApplication.Exit(2);
            return;
        }
        if (!EditorApplication.isPlaying) return;
        var player = Object.FindFirstObjectByType<AC1Player>();
        if (player == null || player.Display == null) return;
        var data = player.Display.GetRawTextureData<byte>();
        int hash = 0;
        for (int i = 0; i < data.Length; i += 404)
            hash = unchecked(hash * 31 + data[i]);
        if (hash == previous) return;
        previous = hash;
        if (++changes < 12) return;
        Debug.Log("AC1 smoke passed: 12 changing Unity texture samples");
        EditorApplication.update -= Check;
        EditorApplication.Exit(0);
    }
}
