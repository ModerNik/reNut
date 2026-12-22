# Pull requests for reNut

- Only create, update, or merge pull requests in `github.com/ModerNik/reNut`. Use `origin` for pushes. Use `upstream` (`masterspike52/reNut`) only for fetching and reading.
- Before pushing or creating a PR, verify that both the fetch and push URLs for `origin` point to `github.com/ModerNik/reNut`. Stop if either points elsewhere or cannot be verified.
- Explicitly select `ModerNik/reNut` as the base repository in every PR write request. A branch name such as `main` or a default repository setting alone is insufficient.
- Skip any PR tool that cannot specify the destination repository before submitting the request. This includes T3's `pull_request_create` while it only accepts branch names. Use an authorized alternative with an explicit destination, such as GitHub's `POST /repos/ModerNik/reNut/pulls`. If none is available, stop before submitting.
- Before updating or merging an existing PR, verify its base repository is `ModerNik/reNut` and its base branch matches the requested target. Never bypass these checks or re-enable pushes to `upstream`.
