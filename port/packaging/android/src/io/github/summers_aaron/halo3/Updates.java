package io.github.summers_aaron.halo3;

import android.app.*;
import android.content.*;
import android.content.pm.*;
import android.os.Build;
import java.io.*;
import java.nio.file.Files;
import java.util.zip.ZipFile;

final class Updates {
    final Context app;
    final SharedPreferences prefs;
    final String version;
    static final DiscImport.Progress SILENT = (name, done, total) -> {};
    Updates(Context context) {
        app = context.getApplicationContext();
        prefs = app.getSharedPreferences("launcher", Context.MODE_PRIVATE);
        try { version = app.getPackageManager().getPackageInfo(app.getPackageName(), 0).versionName; }
        catch (PackageManager.NameNotFoundException e) { throw new AssertionError(e); }
    }
    String assetLine(String file) throws IOException {
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(app.getAssets().open(file), "UTF-8"))) {
            return reader.readLine();
        }
    }
    String endpoint() throws IOException { return prefs.getString("endpoint", assetLine("update-url.txt")); }

    void bundle(File root, DiscImport.Progress progress) throws IOException {
        bundlePack(root, DiscImport.PERFORMANCE, "performance.sha256", "bundle", progress);
        bundlePack(root, DiscImport.XENOS, "original.sha256", "bundle.original", progress);
    }

    private void bundlePack(File root, String name, String manifest, String bundleKey,
                            DiscImport.Progress progress) throws IOException {
        String sha;
        try { sha = assetLine(manifest).split(" ")[0]; }
        catch (FileNotFoundException absent) { return; }
        File pack = new File(root, name);
        if (DiscImport.validPack(pack)) {
            // Keep an Original pack imported before the APK supplied its companion.
            if (name.equals(DiscImport.XENOS) && !prefs.contains(bundleKey)) return;
            if (sha.equals(prefs.getString(bundleKey, "")) ||
                    Release.newer(prefs.getString("hot-tag." + name, ""), version)) return;
        }
        try (android.content.res.AssetFileDescriptor fd = app.getAssets().openFd(name);
             InputStream in = fd.createInputStream()) {
            Release.verifiedCopy(in, pack, fd.getLength(), sha, progress);
        }
        prefs.edit().putString(bundleKey, sha).putString("sha." + name, sha)
                .putString("hot-tag." + name, version)
                .putLong("size." + name, pack.length())
                .putLong("time." + name, pack.lastModified()).apply();
    }

    void defaultPack(File root) throws IOException {
        File pack = new File(root, DiscImport.PERFORMANCE);
        if (!DiscImport.validPack(pack)) return;
        GameIni ini = ini();
        if (ini.get("paths", "shaders_pack", "").isEmpty()) {
            ini.set("paths", "shaders_pack", pack.getAbsolutePath());
            ini.save();
        }
    }
    GameIni ini() throws IOException { return new GameIni(new File(app.getFilesDir(), "halo3.ini")); }

    boolean hot(Release release, String sums, File root, DiscImport.Progress keepChecking) throws IOException {
        boolean changed = false;
        for (Release.Asset asset : release.data) {
            keepChecking.show(asset.name, 0, asset.size);
            File file = new File(root, asset.name);
            String expected = asset.checksum(sums);
            String previous = prefs.getString("hot-tag." + asset.name, "");
            if (file.isFile() && Release.newer(previous, release.tag)) continue;
            if (file.isFile() && expected.equals(prefs.getString("sha." + asset.name, "")) &&
                    file.length() == prefs.getLong("size." + asset.name, -1) &&
                    file.lastModified() == prefs.getLong("time." + asset.name, -1)) continue;
            Release.download(asset, file, expected, keepChecking);
            prefs.edit().putString("sha." + asset.name, expected).putString("hot-tag." + asset.name, release.tag)
                    .putLong("size." + asset.name, file.length()).putLong("time." + asset.name, file.lastModified()).apply();
            changed = true;
        }
        return changed;
    }

    // API 35 requires the creator to opt in for the system installer to open
    // its confirmation activity. This API 35 mode is also supported on API 36.
    @SuppressWarnings("deprecation")
    private static ActivityOptions installOptions() {
        ActivityOptions options = ActivityOptions.makeBasic();
        if (Build.VERSION.SDK_INT >= 35) options.setPendingIntentCreatorBackgroundActivityStartMode(
                ActivityOptions.MODE_BACKGROUND_ACTIVITY_START_ALLOWED);
        return options;
    }

    void install(Release release, String sums, DiscImport.Progress progress) throws IOException {
        File apk = new File(app.getCacheDir(), "halo3-update.apk");
        try {
            Release.download(release.apk, apk, release.apk.checksum(sums), progress);
            PackageInfo archive = app.getPackageManager().getPackageArchiveInfo(apk.toString(), 0);
            if (archive == null || !app.getPackageName().equals(archive.packageName) || archive.versionName == null ||
                    !Release.newer(archive.versionName, version) || Release.newer(release.tag, archive.versionName) ||
                    Release.newer(archive.versionName, release.tag))
                throw new IOException("The APK package or version does not match this Halo 3 release.");
            try {
                PackageInfo installed = app.getPackageManager().getPackageInfo(app.getPackageName(), 0);
                if (archive.getLongVersionCode() < installed.getLongVersionCode())
                    throw new IOException("The release APK has a lower Android version code than the installed build.");
            } catch (PackageManager.NameNotFoundException e) { throw new IOException(e); }
            try (ZipFile zip = new ZipFile(apk)) {
                if (zip.getEntry("lib/arm64-v8a/libhalo3.so") == null) throw new IOException("The APK lacks the ARM64 game library.");
            }
            PackageInstaller installer = app.getPackageManager().getPackageInstaller();
            PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            params.setAppPackageName(app.getPackageName());
            params.setSize(apk.length());
            if (Build.VERSION.SDK_INT >= 31) params.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_REQUIRED);
            int id = installer.createSession(params);
            boolean committed = false;
            try (PackageInstaller.Session session = installer.openSession(id)) {
                try (InputStream in = new FileInputStream(apk); OutputStream out = session.openWrite("base.apk", 0, apk.length())) {
                    DiscImport.copy(in, out, apk.length(), new byte[262144], SILENT);
                    session.fsync(out);
                }
                Intent callback = new Intent(app, InstallResultActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                int flags = PendingIntent.FLAG_UPDATE_CURRENT;
                if (Build.VERSION.SDK_INT >= 31) flags |= PendingIntent.FLAG_MUTABLE;
                PendingIntent result = PendingIntent.getActivity(app, id, callback, flags, installOptions().toBundle());
                session.commit(result.getIntentSender());
                committed = true;
            } finally {
                if (!committed) installer.abandonSession(id);
            }
        } finally { Files.deleteIfExists(apk.toPath()); }
    }
}
