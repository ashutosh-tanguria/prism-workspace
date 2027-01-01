# Pocket distribution review

The local 0.1.1 APK (version code 2) passed its saved SHA-256 check and Android SDK signature verification. The signer is **PRISM Local Evaluation**. The existing identity is reserved for local updates. No public APK is approved. Do not publish a debug build or use the evaluation key for production.

Before distributing a binary, maintainers need to complete each step below.

- Resolve the release runtime dependency graph from [Gradle](../apps/android/build.gradle). Match embedded libraries and models to licenses, notices and corresponding source requirements, including PDFBox, Bouncy Castle, ZXing and AndroidX. The Linux inventory does not cover Pocket.
- Review bundled Text Recognition 16.0.1 and model redistribution under the [ML Kit terms](https://developers.google.com/ml-kit/terms) and GPL distribution obligations. Document the decision or remove the dependency in a separately reviewed build. OCR processes inputs on device. Disclose SDK metrics and possible service contacts to users using the [Android disclosure guidance](https://developers.google.com/ml-kit/android-data-disclosure).
- The source manifest disables backup and cleartext traffic and keeps the provider and job service private. Review the final merged manifest, incoming document grants, exported activity, OCR data flows, parser dependencies and paired network access. A source build alone does not establish safety.
- Establish a protected distribution identity, document the transition from evaluation installs, verify upgrade and recovery with test data, then verify the final APK signature, version and digest. Keep signing materials outside the repository.
