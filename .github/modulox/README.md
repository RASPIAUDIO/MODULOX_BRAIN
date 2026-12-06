# Publish Modulox 2.0

The [Publish Modulox](https://github.com/RASPIAUDIO/MODULOX_BRAIN/actions/workflows/publish-modulox.yml)
workflow publishes the latest commit from `Modulox-Brain-2.0` to the
[web configurator](https://raspiaudio.com/modulox/configurateur/).

1. Push changes to `Modulox-Brain-2.0`. If presets or examples changed, run
   `node editor/build-web.mjs` for the editor. For firmware, build it for the
   [matching hardware profile](https://github.com/RASPIAUDIO/MODULOX_BRAIN/blob/Modulox-Brain-2.0/firmware/BOARDS.md)
   and commit the generated files in `editor/dist/firmware/`, including the manifest.
2. In GitHub Actions, choose **Publish Modulox → Run workflow** and run it
   from `main`. Write access to the repository is sufficient.
3. Wait for the HTTPS verification step. It checks the public editor,
   manifests, and binaries. The
   [deployment.json](https://raspiaudio.com/modulox/configurateur/deployment.json)
   file identifies the deployed commit.

The workflow deploys the static site with firmware updates and factory images
for both hardware models. The first job builds and verifies the package. The
second uses the `MODULOX_DEPLOY_KEY` secret in the `modulox-production`
environment to send it to the dedicated SSH account. The server verifies the
package, switches to the new deployment atomically, and retains the two previous deployments.
