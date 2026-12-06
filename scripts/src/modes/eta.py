import typing

if typing.TYPE_CHECKING:
    from ..kortlinje import Kortlinje


class Eta:
    HOSTS: typing.Final[tuple[str, ...]] = (
        "data.etabus.gov.hk",
        "rt.data.gov.hk",
        "data.etagmb.gov.hk",
        "opendata.mtr.com.hk",
    )
    NAME: typing.Final[str] = "ETA"

    def __init__(self, project: "Kortlinje") -> None:
        """Initialize the ETA mode with a project reference."""
        self.project = project

    def configure(self) -> None:
        if self.project.certificate:
            for hostname in self.HOSTS:
                self.project.certificate.add_host(hostname)
