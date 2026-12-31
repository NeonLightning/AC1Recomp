using UnityEditor;
using UnityEditor.SceneManagement;
using UnityEditor.Build.Reporting;
using UnityEngine;

public static class AC1Build
{
    public static void Linux() => Build(BuildTarget.StandaloneLinux64, "../../build/AC1Unity.x86_64");
    public static void Windows() => Build(BuildTarget.StandaloneWindows64, "../../build-win/AC1Unity.exe");

    static void Build(BuildTarget target, string output)
    {
        const string scene = "Assets/AC1.unity";
        if (!System.IO.File.Exists(scene)) {
            var empty = EditorSceneManager.NewScene(NewSceneSetup.EmptyScene, NewSceneMode.Single);
            if (!EditorSceneManager.SaveScene(empty, scene))
                throw new System.Exception("Cannot save AC1 scene");
        }
        PlayerSettings.SplashScreen.show = false;
        PlayerSettings.productName = "AC1Unity";
        PlayerSettings.bundleVersion = System.IO.File.ReadAllText("../../../VERSION").Trim();
        PlayerSettings.fullScreenMode = FullScreenMode.Windowed;
        PlayerSettings.defaultScreenWidth = 960;
        PlayerSettings.defaultScreenHeight = 540;
        PlayerSettings.resizableWindow = true;
        if (target == BuildTarget.StandaloneWindows64) {
            PlayerSettings.SetUseDefaultGraphicsAPIs(target, false);
            PlayerSettings.SetGraphicsAPIs(target, new[] {UnityEngine.Rendering.GraphicsDeviceType.Vulkan, UnityEngine.Rendering.GraphicsDeviceType.Direct3D11});
        }
        var report = BuildPipeline.BuildPlayer(new[] {scene}, System.IO.Path.GetFullPath(output), target, BuildOptions.None);
        if (report.summary.result != BuildResult.Succeeded)
            throw new System.Exception(target + " player build failed");
    }
}
