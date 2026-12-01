import java.security.MessageDigest

plugins {
    id("com.android.application")
}

// Bots, Plugins und Schriften kommen als Assets ins APK. asset_index.txt listet alle Dateien
// (die App kopiert sie beim ersten Start bzw. nach einem Update in ihren Ordner).
val chessAssetsDir = layout.buildDirectory.dir("generated/chessassets")
val chessAssets = tasks.register("chessAssets") {
    val repo = rootDir.parentFile
    inputs.dir(File(repo, "bots"))
    inputs.dir(File(repo, "plugins"))
    inputs.dir(File(repo, "assets"))
    outputs.dir(chessAssetsDir)
    doLast {
        val out = chessAssetsDir.get().asFile
        out.deleteRecursively()
        out.mkdirs()
        val files = mutableListOf<String>()
        val md = MessageDigest.getInstance("SHA-256")
        for (name in listOf("bots", "plugins", "assets")) {
            val src = File(repo, name)
            src.walkTopDown().filter { it.isFile }.sortedBy { it.path }.forEach { f ->
                val rel = name + "/" + f.relativeTo(src).invariantSeparatorsPath
                val target = File(out, rel)
                target.parentFile.mkdirs()
                f.copyTo(target, overwrite = true)
                files += rel
                md.update(rel.toByteArray())
                md.update(f.readBytes())
            }
        }
        val hash = md.digest().joinToString("") { "%02x".format(it) }
        File(out, "asset_index.txt").writeText("#" + hash + "\n" + files.joinToString("\n") + "\n")
    }
}

// Versionsnummer aus der VERSION-Datei im Projektordner (dieselbe wie am PC)
val chessVersion = File(rootDir.parentFile, "VERSION").readText().trim()
val chessVersionCode = chessVersion.split(".").map { it.filter(Char::isDigit).ifEmpty { "0" }.toInt() }
    .let { (it.getOrElse(0) { 0 } * 10000) + (it.getOrElse(1) { 0 } * 100) + it.getOrElse(2) { 0 } }

android {
    namespace = "de.chessengine.app"
    compileSdk = 36
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "de.chessengine.app"
        minSdk = 30  // Android 11: Bild-Decoder des Systems fuer Plugin-Icons und Figurenbilder
        targetSdk = 36
        versionCode = chessVersionCode
        versionName = chessVersion
        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=c++_static", "-DCHESS_BUILD_GUI=ON")
            }
        }
        ndk {
            // Handys (arm64) und der Emulator am PC (x86_64)
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../../CMakeLists.txt")
            version = "3.22.1"
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            // Zum Weitergeben selbst signieren; zum Ausprobieren reicht die Debug-APK
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    sourceSets {
        getByName("main") {
            assets.srcDir(chessAssetsDir.get().asFile)  // feste Pfadangabe; erzeugt von der Aufgabe chessAssets (vor jedem Build)
        }
    }

    packaging {
        // Stockfish liegt als libstockfish.so bei und muss als Datei entpackt werden, damit Android sie ausfuehren darf
        jniLibs {
            useLegacyPackaging = true
        }
    }
}

tasks.named("preBuild") {
    dependsOn(chessAssets)
}
