/*
* Notes:
* - nca's that use title key encryption are decrypted using Tegra SE, whereas
*   standard crypto uses software decryption.
*   The latter is almost always (slightly) faster, and removed the need for es patch.
*/

#pragma once

#include "fs.hpp"
#include "source/base.hpp"
#include "container/base.hpp"
#include "ui/progress_box.hpp"
#include <memory>
#include <functional>
#include <optional>
#include <vector>

namespace sphaira::yati {

struct Config {
    bool sd_card_install{};

    // enables downgrading patch / data patch (dlc) version.
    bool allow_downgrade{};

    // ignores the install if already installed.
    // checks that every nca is available.
    bool skip_if_already_installed{};

    // installs tickets only.
    bool ticket_only{};

    // flags to enable / disable install of specific types.
    bool skip_base{};
    bool skip_patch{};
    bool skip_addon{};
    bool skip_data_patch{};
    bool skip_ticket{};

    // enables the option to skip sha256 verification.
    bool skip_nca_hash_verify{};

    // enables the option to skip rsa nca fixed key verification.
    bool skip_rsa_header_fixed_key_verify{};

    // enables the option to skip rsa npdm fixed key verification.
    bool skip_rsa_npdm_fixed_key_verify{};

    // if set, it will ignore the distribution bit in the nca header.
    bool ignore_distribution_bit{};

    // converts a personalised ticket to common.
    bool convert_to_common_ticket{};

    // converts titlekey to standard crypto, also known as "ticketless".
    // this will not work with addon (dlc), so, addon tickets will be installed.
    bool convert_to_standard_crypto{};

    // encrypts the keak with master key 0, this allows the game to be launched on every fw.
    // implicitly performs standard crypto.
    bool lower_master_key{};

    // sets the system_firmware field in the cnmt extended header.
    // if mkey is higher than fw version, the game still won't launch
    // as the fw won't have the key to decrypt keak.
    bool lower_system_version{};

    // if not empty, only content whose id is listed is installed.
    std::vector<u64> title_ids{};

    // NXDock: a repair. Content already in the storage is kept; only what is missing is
    // downloaded, and the content meta is registered again.
    bool repair{};

    // NXDock: what the console has already is not downloaded again (16A). An NCA with the same
    // content id in the storage the install goes to is kept; one in the other storage is copied
    // over from there (and checked). Set for every install that is not a stream.
    bool reuse_installed{};
};

// overridable options, set to avoid
struct ConfigOverride {
    std::optional<bool> sd_card_install{};
    std::optional<bool> skip_nca_hash_verify{};
    std::optional<bool> skip_rsa_header_fixed_key_verify{};
    std::optional<bool> skip_rsa_npdm_fixed_key_verify{};
    std::optional<bool> ignore_distribution_bit{};
    std::optional<bool> convert_to_common_ticket{};
    std::optional<bool> convert_to_standard_crypto{};
    std::optional<bool> lower_master_key{};
    std::optional<bool> lower_system_version{};

    // installs only the content whose id is listed, skipping the rest of the
    // container. on a random access source a skipped content costs one cnmt nca.
    std::vector<u64> title_ids{};

    // NXDock: see Config::repair.
    std::optional<bool> repair{};

    // NXDock: the ticket of a content installed, put back without its parts (7A of the new tools).
    std::optional<bool> ticket_only{};

    // NXDock: an older update in place of the one installed (20A); the launch version goes back
    // with it.
    std::optional<bool> allow_downgrade{};

    // NXDock: going on after the console went off (23A). `part` is told of every part when its
    // placeholder is made, and again once its SHA-256 matched and it was flushed (with its
    // decrypted header); `before` is asked, before a part is downloaded, whether a checked
    // placeholder of it is there from before (and gives its header back; null to ask only).
    struct Resume {
        std::function<void(const NcmContentId&, const NcmPlaceHolderId&, s64, bool, const void*, size_t)> part;
        std::function<bool(const NcmContentId&, NcmPlaceHolderId&, void*, size_t)> before;
    } resume{};

    // NXDock: installs content that needs a newer firmware than the console's, after the
    // check before installing warned about it and the user went on.
    bool allow_newer_firmware{};

    // NXDock: asked only when the fixed-key signature of an NCA header does not match (a file
    // some tool changed): true installs it anyway, as the console has sigpatches. Null refuses it.
    bool (*modified_header_ok)(){};

    // NXDock: reads the CNMTs only (they are small) and tells in the box what the contents need:
    // the firmware, and for a DLC the version of its game. Nothing is installed.
    bool check_only{};
};

Result InstallFromContainer(ui::ProgressBox* pbox, container::Base* container, const ConfigOverride& override = {});
Result InstallFromCollections(ui::ProgressBox* pbox, source::Base* source, const container::Collections& collections, const ConfigOverride& override = {});

} // namespace sphaira::yati
