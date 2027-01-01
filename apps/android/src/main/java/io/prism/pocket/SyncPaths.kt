package io.prism.pocket

/** Library-relative, case-sensitive names. Match complete path components only. */
internal class SyncPaths(raw: String) {
    private val roots = raw.lines().filter(String::isNotEmpty)
    fun includes(path: String) = roots.isEmpty() || roots.any { path == it || path.startsWith("$it/") }
    fun traverse(path: String) = includes(path) || roots.any { it.startsWith("$path/") }
}
