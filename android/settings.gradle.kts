// Android-Version von ChessEngine: dieselbe C++-Oberflaeche (SDL2 + Dear ImGui) als App.
// Bauen: im Ordner android  ->  gradlew assembleDebug   (APK: app/build/outputs/apk/debug)
pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
    }
}
rootProject.name = "ChessEngine"
include(":app")
