// Maya for Android: SDL3's Java activity around the same C++ program as
// the desktop version (CMakeLists.txt at the repository root).
import java.util.Properties

plugins {
    id("com.android.application")
}

val repo: File = rootDir.parentFile
val tmVersion = repo.resolve("VERSION").readText().trim()
val tmVersionCode = tmVersion.split(".").map { it.toInt() }.let { (a, b, c) -> a * 10000 + b * 100 + c }

// Reuse the sources the desktop build already downloaded, when they are there.
val depArgs = listOf("SDL3" to "sdl3-src", "IMGUI" to "imgui-src", "MINIMP3" to "minimp3-src").mapNotNull { (name, dir) ->
    val d = repo.resolve("build/_deps/$dir")
    if (d.isDirectory) "-DFETCHCONTENT_SOURCE_DIR_$name=${d.absolutePath.replace('\\', '/')}" else null
}

// Release signing key: kept outside the repository, in a properties file with
// storeFile, storePassword, keyAlias and keyPassword.
val signingFile = File(System.getenv("MAYA_SIGNING") ?: "${System.getProperty("user.home")}/.android/maya-signing.properties")
val signing = Properties().apply { if (signingFile.exists()) signingFile.inputStream().use { load(it) } }

android {
    namespace = "io.github.ald3b4r4n.maya"
    compileSdk = 35
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "io.github.ald3b4r4n.maya"
        minSdk = 26
        targetSdk = 35
        versionCode = tmVersionCode
        versionName = tmVersion
        ndk { abiFilters += listOf("arm64-v8a") }
        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DANDROID_STL=c++_static",
                    "-DCMAKE_BUILD_TYPE=Release",
                ) + depArgs
                targets += listOf("Maya")
            }
        }
    }

    signingConfigs {
        if (signing.containsKey("storeFile")) {
            create("release") {
                storeFile = File(signing.getProperty("storeFile"))
                storePassword = signing.getProperty("storePassword")
                keyAlias = signing.getProperty("keyAlias")
                keyPassword = signing.getProperty("keyPassword")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.findByName("release") ?: signingConfigs.getByName("debug")
        }
    }

    externalNativeBuild {
        cmake {
            path = repo.resolve("CMakeLists.txt")
            version = "3.31.6"
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    lint {
        abortOnError = false
        checkReleaseBuilds = false
    }
}

// Name the APK after the version: Maya-0.1.0-android-arm64.apk
android.applicationVariants.all {
    outputs.all {
        (this as com.android.build.gradle.internal.api.BaseVariantOutputImpl).outputFileName =
            "Maya-$tmVersion-android-arm64.apk"
    }
}
