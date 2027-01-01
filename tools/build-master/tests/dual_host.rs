use build_master::firmware;
use std::{env, fs, path::PathBuf};

#[test]
#[ignore = "Requires Z7II_STOCK_FIRMWARE fixture"]
fn builds_the_r51_dual_e6_update() {
    let input = PathBuf::from(env::var_os("Z7II_STOCK_FIRMWARE").expect("Set Z7II_STOCK_FIRMWARE"));
    let temp = tempfile::tempdir().unwrap();
    let output = temp.path().join("Z7_2_0170.bin");
    let report = firmware::build(&input, &output, |_| {}).unwrap();
    assert_eq!(
        report.sha256,
        "b2861504d96dcc96037acfba6c9332af62c38ce7775d6a5b1b67a4a7ac88fcd6"
    );
    let manifest: serde_json::Value =
        serde_json::from_slice(&fs::read(report.manifest).unwrap()).unwrap();
    assert_eq!(manifest["host_version"], "1.70-r5.1");
    assert_eq!(manifest["package_bytes"], 48_499_208);
    assert_eq!(manifest["roundtrip_verified"], true);
    assert_eq!(manifest["camera_verified"], false);
    assert_eq!(
        manifest["changed_members"],
        serde_json::json!(["eg1840_mas_01700", "eg1840_sla_01700"])
    );
}
